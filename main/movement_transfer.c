#include "movement_transfer.h"
#include "movement_transfer_http.h"

#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "lwip/sockets.h"
#include "movement_backup.h"
#include "movement_dns.h"
#include "nvs_flash.h"

#define SECOND_US INT64_C(1000000)
#define BACKUP_SESSION_US (120 * SECOND_US)
#define CLOCK_SESSION_US (60 * SECOND_US)
#define RESPONSE_GRACE_US (2 * SECOND_US)

extern const char transfer_page[] __asm__("_binary_movement_transfer_html_start");

// These response strings are drawn by the browser's font.
static const char use_device_address[] = "请使用设备屏幕上的地址"; // glyph-check: ignore
static const char closed_transfer[] = "本次传输已结束，请在设备上重新开启热点"; // glyph-check: ignore
static const char out_of_memory[] = "设备内存不足，请稍后重试"; // glyph-check: ignore
static const char export_failed[] = "无法生成备份"; // glyph-check: ignore
static const char use_device_page[] = "请从设备网页发起操作"; // glyph-check: ignore
static const char invalid_size[] = "备份文件大小不正确"; // glyph-check: ignore
static const char incomplete_file[] = "文件未收完整，请重试"; // glyph-check: ignore
static const char invalid_file[] = "备份格式有误或文件已损坏"; // glyph-check: ignore
static const char upload_received[] = "备份已接收，请在设备上确认导入"; // glyph-check: ignore
static const char invalid_clock[] = "手机时间无效，请检查日期和时间"; // glyph-check: ignore
static const char clock_received[] = "已发送手机时间，请查看设备屏幕"; // glyph-check: ignore
static const char clock_save_failed[] = "未能同步手机时间，请刷新后重试"; // glyph-check: ignore
static const char clock_synced[] = "已同步手机时间"; // glyph-check: ignore

static httpd_handle_t s_server;
static esp_netif_t *s_ap;
static int s_dns_socket = -1;
static uint32_t s_portal_address;
static bool s_network_initialized, s_event_loop_ready, s_wifi_initialized, s_wifi_running;
static atomic_bool s_accepting, s_needs_clock, s_clock_pending;
static atomic_int s_event;
// These fields are immutable while serving, or published once with s_event.
static const movement_log_t *s_log;
static int64_t s_deadline, s_finished_at;
static void *s_upload;
static passport_transfer_options_t s_options;
static unsigned s_upload_count;
// The HTTP task publishes this once per session using s_clock_pending.
static movement_clock_sample_t s_phone_clock;

static bool backup_enabled(void)
{
    return s_log || s_options.route_count;
}

static bool accepting_requests(void)
{
    return atomic_load(&s_accepting) && atomic_load(&s_event) == MOVEMENT_TRANSFER_ACTIVE &&
           (s_options.route_count || esp_timer_get_time() < s_deadline);
}

esp_err_t passport_http_error(httpd_req_t *request, const char *status, const char *message)
{
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(request, "Connection", "close");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_sendstr(request, message);
    // Close the connection without draining a rejected request body.
    return ESP_FAIL;
}

static bool local_host(httpd_req_t *request)
{
    char host[sizeof(MOVEMENT_TRANSFER_HOST ":80")];
    return httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) == ESP_OK &&
           (!strcmp(host, MOVEMENT_TRANSFER_HOST) || !strcmp(host, MOVEMENT_TRANSFER_HOST ":80"));
}

bool passport_http_check(httpd_req_t *request)
{
    if (!local_host(request)) {
        passport_http_error(request, "403 Forbidden", use_device_address);
        return false;
    }
    if (!accepting_requests()) {
        passport_http_error(request, "409 Conflict", closed_transfer);
        return false;
    }
    if (request->method != HTTP_GET) {
        // Cross-origin forms cannot set this header and the server has no CORS preflight.
        char intent[2];
        if (httpd_req_get_hdr_value_str(request, "X-Passport-Transfer", intent, sizeof(intent)) != ESP_OK ||
            strcmp(intent, "1")) {
            passport_http_error(request, "403 Forbidden", use_device_page);
            return false;
        }
    }
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    return true;
}

bool passport_http_receive(httpd_req_t *request, char *data, size_t size)
{
    int64_t deadline = esp_timer_get_time() + 15 * SECOND_US;
    for (size_t received = 0; received < size;) {
        if (!accepting_requests() || esp_timer_get_time() >= deadline) {
            return false;
        }
        int bytes = httpd_req_recv(request, data + received, size - received);
        if (bytes <= 0) {
            return false;
        }
        received += (size_t)bytes;
    }
    return accepting_requests();
}

static void finish_transfer(movement_transfer_event_t event)
{
    s_finished_at = esp_timer_get_time();
    atomic_store(&s_event, event);
}

static esp_err_t redirect_to_portal(httpd_req_t *request)
{
    httpd_resp_set_status(request, "302 Found");
    httpd_resp_set_hdr(request, "Location", "http://" MOVEMENT_TRANSFER_HOST "/");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, "Open the device portal.");
}

static esp_err_t portal_not_found(httpd_req_t *request, httpd_err_code_t code)
{
    if (request->method == HTTP_GET && !local_host(request) && accepting_requests()) {
        return redirect_to_portal(request);
    }
    return httpd_resp_send_err(request, code, NULL);
}

static esp_err_t serve_page(httpd_req_t *request)
{
    if (!local_host(request) && accepting_requests()) {
        return redirect_to_portal(request);
    }
    if (!passport_http_check(request)) {
        return ESP_FAIL;
    }
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Content-Security-Policy",
        "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
        "connect-src 'self'; base-uri 'none'; frame-ancestors 'none'");
    return httpd_resp_sendstr(request, s_options.page ? s_options.page : transfer_page);
}

static esp_err_t serve_session(httpd_req_t *request)
{
    if (!passport_http_check(request)) {
        return ESP_FAIL;
    }
    char body[48];
    snprintf(body, sizeof(body), "{\"backup\":%s,\"clock\":%s}",
             backup_enabled() ? "true" : "false", atomic_load(&s_needs_clock) ? "true" : "false");
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_sendstr(request, body);
}

static esp_err_t export_backup(httpd_req_t *request)
{
    if (!passport_http_check(request)) {
        return ESP_FAIL;
    }
    size_t size = movement_backup_size(s_log);
    uint8_t *data = malloc(size);
    if (!data) {
        return passport_http_error(request, "503 Service Unavailable", out_of_memory);
    }
    if (!movement_backup_write(s_log, data, size)) {
        free(data);
        return passport_http_error(request, "500 Internal Server Error", export_failed);
    }
    httpd_resp_set_type(request, "application/octet-stream");
    httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=passport-td.tdbak");
    esp_err_t error = httpd_resp_send(request, (const char *)data, size);
    free(data);
    if (error == ESP_OK) {
        finish_transfer(MOVEMENT_TRANSFER_EXPORTED);
    }
    return error;
}

static esp_err_t import_backup(httpd_req_t *request)
{
    if (!passport_http_check(request)) {
        return ESP_FAIL;
    }
    size_t size = request->content_len;
    if (size < MOVEMENT_BACKUP_HEADER_SIZE || size > MOVEMENT_BACKUP_MAX_SIZE) {
        return passport_http_error(request, "400 Bad Request", invalid_size);
    }
    uint8_t *data = malloc(size);
    if (!data) {
        return passport_http_error(request, "503 Service Unavailable", out_of_memory);
    }
    if (!passport_http_receive(request, (char *)data, size)) {
        free(data);
        return passport_http_error(request, "408 Request Timeout", incomplete_file);
    }
    unsigned count;
    if (!movement_backup_read(data, size, (uint32_t *)data, MOVEMENT_CAPACITY, &count)) {
        free(data);
        return passport_http_error(request, "400 Bad Request", invalid_file);
    }
    if (!accepting_requests()) {
        free(data);
        return passport_http_error(request, "409 Conflict", closed_transfer);
    }

    s_upload = data;
    s_upload_count = count;
    finish_transfer(MOVEMENT_TRANSFER_UPLOADED);
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(request, upload_received);
}

static esp_err_t receive_clock(httpd_req_t *request)
{
    if (!passport_http_check(request)) {
        return ESP_FAIL;
    }
    if (!atomic_load(&s_needs_clock)) {
        return passport_http_error(request, "409 Conflict", closed_transfer);
    }
    char digits[MOVEMENT_PHONE_TIME_MAX_DIGITS];
    size_t size = request->content_len;
    if (!size || size > sizeof(digits)) {
        return passport_http_error(request, "400 Bad Request", invalid_clock);
    }
    if (!passport_http_receive(request, digits, size)) {
        return passport_http_error(request, "408 Request Timeout", closed_transfer);
    }
    movement_clock_sample_t sample;
    if (!movement_clock_parse(digits, size, esp_timer_get_time(), &sample)) {
        return passport_http_error(request, "400 Bad Request", invalid_clock);
    }
    if (s_options.sync_clock) {
        if (!s_options.sync_clock(sample)) {
            return passport_http_error(request, "503 Service Unavailable", clock_save_failed);
        }
        atomic_store(&s_needs_clock, false);
        httpd_resp_set_type(request, "text/plain; charset=utf-8");
        return httpd_resp_sendstr(request, clock_synced);
    }

    s_phone_clock = sample;
    atomic_store(&s_needs_clock, false);
    atomic_store(&s_clock_pending, true);
    if (!backup_enabled()) {
        finish_transfer(MOVEMENT_TRANSFER_CLOCK_RECEIVED);
    }
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(request, clock_received);
}

static esp_err_t start_server(void)
{
    static const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = serve_page},
        {.uri = "/session", .method = HTTP_GET, .handler = serve_session},
        {.uri = "/clock", .method = HTTP_POST, .handler = receive_clock},
        // Register file operations only when backup was opened on the device.
        {.uri = "/backup", .method = HTTP_GET, .handler = export_backup},
        {.uri = "/restore", .method = HTTP_POST, .handler = import_backup},
    };
    const size_t route_count = sizeof(routes) / sizeof(routes[0]) - (s_log ? 0 : 2);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = route_count + s_options.route_count;
    if (s_options.route_count) {
        config.stack_size = 6144;
    }
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    esp_err_t error = httpd_start(&s_server, &config);
    for (size_t i = 0; error == ESP_OK && i < route_count; ++i) {
        error = httpd_register_uri_handler(s_server, &routes[i]);
    }
    for (size_t i = 0; error == ESP_OK && i < s_options.route_count; ++i) {
        error = httpd_register_uri_handler(s_server, &s_options.routes[i]);
    }
    return error == ESP_OK ? httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, portal_not_found) : error;
}

static esp_err_t start_portal_dns(void)
{
    esp_netif_ip_info_t info;
    esp_err_t error = esp_netif_get_ip_info(s_ap, &info);
    if (error != ESP_OK) {
        return error;
    }
    const struct sockaddr_in local = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = info.ip.addr,
    };
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
        return ESP_FAIL;
    }
    if (fcntl(fd, F_SETFL, O_NONBLOCK) == -1 || bind(fd, (const struct sockaddr *)&local, sizeof(local)) != 0) {
        close(fd);
        return ESP_FAIL;
    }

    // DHCP must advertise the portal's DNS address before the first client joins.
    esp_netif_dns_info_t dns = {.ip = {.type = ESP_IPADDR_TYPE_V4, .u_addr.ip4 = info.ip}};
    uint8_t offer_dns = 1;
    error = esp_netif_set_dns_info(s_ap, ESP_NETIF_DNS_MAIN, &dns);
    if (error == ESP_OK) {
        error = esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER,
                                      &offer_dns, sizeof(offer_dns));
    }
    if (error != ESP_OK) {
        close(fd);
        return error;
    }
    s_portal_address = info.ip.addr;
    s_dns_socket = fd;
    return ESP_OK;
}

static void poll_portal_dns(void)
{
    if (s_dns_socket < 0) {
        return;
    }
    // Bound work per app tick. One extra byte identifies oversized requests.
    static uint8_t packet[MOVEMENT_DNS_MAX_SIZE + 1];
    for (unsigned i = 0; i < 4; ++i) {
        struct sockaddr_in peer;
        socklen_t peer_size = sizeof(peer);
        ssize_t size = recvfrom(s_dns_socket, packet, sizeof(packet), 0,
                                (struct sockaddr *)&peer, &peer_size);
        if (size < 0) {
            return;
        }
        size_t reply_size = movement_dns_reply(packet, (size_t)size, sizeof(packet), s_portal_address);
        if (reply_size) {
            sendto(s_dns_socket, packet, reply_size, 0, (const struct sockaddr *)&peer, peer_size);
        }
    }
}

static esp_err_t prepare_network(void)
{
    if (!s_network_initialized) {
        // The default NVS is used only for PHY calibration. Records live separately.
        esp_err_t error = nvs_flash_init();
        if (error != ESP_OK) {
            return error;
        }
        error = esp_netif_init();
        if (error != ESP_OK) {
            return error;
        }
        s_network_initialized = true;
    }
    if (!s_event_loop_ready) {
        esp_err_t error = esp_event_loop_create_default();
        if (error != ESP_OK) {
            return error;
        }
        s_event_loop_ready = true;
    }

    esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_WIFI_AP();
    s_ap = esp_netif_new(&netif_config);
    if (!s_ap) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t error = esp_netif_attach_wifi_ap(s_ap);
    return error == ESP_OK ? esp_wifi_set_default_wifi_ap_handlers() : error;
}

static esp_err_t start_transfer(const movement_log_t *log, const passport_transfer_options_t *options,
                                bool needs_clock, char ssid[MOVEMENT_TRANSFER_SSID_SIZE])
{
    if (s_server || s_ap || s_wifi_initialized || s_upload || s_dns_socket >= 0) {
        return ESP_ERR_INVALID_STATE;
    }
    s_options = options ? *options : (passport_transfer_options_t){0};
    s_log = log;
    uint8_t mac[6];
    esp_err_t error = esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    if (error != ESP_OK) {
        return error;
    }
    error = prepare_network();
    if (error != ESP_OK) {
        return error;
    }
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;
    error = esp_wifi_init(&config);
    if (error != ESP_OK) {
        return error;
    }
    s_wifi_initialized = true;
    wifi_config_t ap = {
        .ap = {
            .channel = 1,
            .max_connection = 1,
            .authmode = WIFI_AUTH_OPEN,
        },
    };
    snprintf(ssid, MOVEMENT_TRANSFER_SSID_SIZE, "%s-%02x%02x%02x",
             s_options.ssid_prefix ? s_options.ssid_prefix : "Passport-TD",
             (unsigned)mac[3], (unsigned)mac[4], (unsigned)mac[5]);
    ap.ap.ssid_len = strlen(ssid);
    memcpy(ap.ap.ssid, ssid, ap.ap.ssid_len);
    error = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (error == ESP_OK) {
        error = esp_wifi_set_mode(WIFI_MODE_AP);
    }
    if (error == ESP_OK) {
        error = esp_wifi_set_config(WIFI_IF_AP, &ap);
    }
    if (error != ESP_OK) {
        return error;
    }

    s_deadline = esp_timer_get_time() + (backup_enabled() ? BACKUP_SESSION_US : CLOCK_SESSION_US);
    atomic_store(&s_event, MOVEMENT_TRANSFER_ACTIVE);
    atomic_store(&s_needs_clock, needs_clock);
    atomic_store(&s_accepting, true);
    error = start_server();
    if (error != ESP_OK) {
        return error;
    }
    error = start_portal_dns();
    if (error != ESP_OK) {
        ESP_LOGW("movement_transfer", "Portal DNS unavailable: %s", esp_err_to_name(error));
    }
    s_wifi_running = true;
    return esp_wifi_start();
}

esp_err_t movement_transfer_start(const movement_log_t *log, bool needs_clock,
                                  char ssid[MOVEMENT_TRANSFER_SSID_SIZE])
{
    return start_transfer(log, NULL, needs_clock, ssid);
}

esp_err_t passport_transfer_start(const passport_transfer_options_t *options, bool needs_clock,
                                  char ssid[MOVEMENT_TRANSFER_SSID_SIZE])
{
    return start_transfer(NULL, options, needs_clock, ssid);
}

movement_transfer_event_t movement_transfer_poll(int64_t now, unsigned *seconds_left)
{
    if (s_options.route_count) {
        poll_portal_dns();
        *seconds_left = 0;
        return MOVEMENT_TRANSFER_ACTIVE;
    }
    movement_transfer_event_t event = atomic_load(&s_event);
    // Let the browser receive the response before stopping the AP.
    if (event != MOVEMENT_TRANSFER_ACTIVE) {
        *seconds_left = 0;
        return now >= s_finished_at + RESPONSE_GRACE_US ? event : MOVEMENT_TRANSFER_ACTIVE;
    }
    int64_t remaining = s_deadline - now;
    if (remaining <= 0) {
        *seconds_left = 0;
        return MOVEMENT_TRANSFER_EXPIRED;
    }
    poll_portal_dns();
    *seconds_left = (unsigned)((remaining + SECOND_US - 1) / SECOND_US);
    return MOVEMENT_TRANSFER_ACTIVE;
}

bool movement_transfer_take_clock(movement_clock_sample_t *sample)
{
    if (!atomic_exchange(&s_clock_pending, false)) {
        return false;
    }
    *sample = s_phone_clock;
    return true;
}

void passport_transfer_begin_close(void)
{
    atomic_store(&s_accepting, false);
}

esp_err_t passport_transfer_stop(void **upload, unsigned *count)
{
    passport_transfer_begin_close();
    if (s_dns_socket >= 0) {
        close(s_dns_socket);
        s_dns_socket = -1;
    }
    if (s_server) {
        esp_err_t error = httpd_stop(s_server);
        if (error != ESP_OK) {
            return error;
        }
        s_server = NULL;
    }
    esp_err_t error = ESP_OK;
    if (s_wifi_running) {
        error = esp_wifi_stop();
        if (error == ESP_OK || error == ESP_ERR_WIFI_NOT_STARTED || error == ESP_ERR_WIFI_NOT_INIT) {
            s_wifi_running = false;
            error = ESP_OK;
        }
    }
    if (error != ESP_OK) {
        return error;
    }
    if (s_wifi_initialized) {
        error = esp_wifi_deinit();
        if (error != ESP_OK && error != ESP_ERR_WIFI_NOT_INIT) {
            return error;
        }
        s_wifi_initialized = false;
    }
    if (s_ap) {
        esp_netif_destroy_default_wifi(s_ap);
        s_ap = NULL;
    }
    if (upload) {
        *upload = s_upload;
        *count = s_upload_count;
    } else {
        free(s_upload);
    }
    atomic_store(&s_clock_pending, false);
    s_upload = NULL;
    s_upload_count = 0;
    s_log = NULL;
    s_options = (passport_transfer_options_t){0};
    return ESP_OK;
}

esp_err_t movement_transfer_stop(uint32_t **stamps, unsigned *count)
{
    void *upload;
    esp_err_t error = passport_transfer_stop(stamps ? &upload : NULL, count);
    if (error == ESP_OK && stamps) {
        *stamps = upload;
    }
    return error;
}
