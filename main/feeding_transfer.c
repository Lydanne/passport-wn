#include "feeding_transfer.h"
#include "movement_transfer_http.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

extern const char feeding_transfer_page[] __asm__("_binary_feeding_transfer_html_start");

static feeding_web_request_t s_closed;
static _Atomic(feeding_web_request_t *) s_request = &s_closed;
static SemaphoreHandle_t s_done;
static StaticSemaphore_t s_done_buffer;

static feeding_web_result_t submit(feeding_web_request_t *request)
{
    // A single HTTP worker keeps the request struct alive until the app replies.
    feeding_web_request_t *expected = NULL;
    if (!atomic_compare_exchange_strong(&s_request, &expected, request)) {
        return FEED_WEB_CLOSED;
    }
    xSemaphoreTake(s_done, portMAX_DELAY);
    return request->result;
}

void feeding_transfer_service(bool closing, feeding_web_handler_t handle, int64_t now)
{
    feeding_web_request_t *request;
    if (closing) {
        request = atomic_exchange(&s_request, &s_closed);
        passport_transfer_begin_close();
    } else {
        request = atomic_load(&s_request);
    }
    if (!request || request == &s_closed) {
        return;
    }
    handle(request, now);
    if (!closing) {
        atomic_store(&s_request, NULL);
    }
    xSemaphoreGive(s_done);
}

static esp_err_t send_error(httpd_req_t *http, feeding_web_result_t result)
{
    static const struct {
        const char *status, *message;
    } errors[] = {
        [FEED_WEB_CLOSED] = {"409 Conflict", "热点正在关闭，请在设备上重新开启数据管理"}, // glyph-check: ignore
        [FEED_WEB_INVALID] = {"400 Bad Request", "请求无效，请刷新网页后重试"}, // glyph-check: ignore
        [FEED_WEB_STALE] = {"409 Conflict", "数据已变化，请刷新后重试"}, // glyph-check: ignore
        [FEED_WEB_PENDING] = {"409 Conflict", "请先确认或取消当前导入"}, // glyph-check: ignore
        [FEED_WEB_FULL] = {"409 Conflict", "记录空间不足，最多可保存 1024 笔"}, // glyph-check: ignore
        [FEED_WEB_MEMORY] = {"503 Service Unavailable", "设备内存不足，请稍后重试"}, // glyph-check: ignore
        [FEED_WEB_STORAGE] = {"503 Service Unavailable", "设备保存失败，请稍后重试"}, // glyph-check: ignore
        [FEED_WEB_CLOCK_REQUIRED] = {"409 Conflict", "请先同步设备时间"}, // glyph-check: ignore
        [FEED_WEB_FUTURE] = {"400 Bad Request", "记录时间不能晚于设备当前时间"}, // glyph-check: ignore
    };
    return passport_http_error(http, errors[result].status, errors[result].message);
}

static bool read_number(const char **input, uint64_t limit, uint64_t *value)
{
    const char *p = *input;
    if (*p < '0' || *p > '9') {
        return false;
    }
    uint64_t number = 0;
    do {
        unsigned digit = (unsigned)(*p++ - '0');
        if (number > limit / 10 || (number == limit / 10 && digit > limit % 10)) {
            return false;
        }
        number = number * 10 + digit;
    } while (*p >= '0' && *p <= '9');
    *input = p;
    *value = number;
    return true;
}

static bool query_string(httpd_req_t *http, char *query, size_t size)
{
    esp_err_t result = httpd_req_get_url_query_str(http, query, size);
    return result == ESP_OK || result == ESP_ERR_NOT_FOUND;
}

static bool query_number(const char *query, const char *key, uint32_t *output)
{
    char text[sizeof("4294967295")];
    esp_err_t result = httpd_query_key_value(query, key, text, sizeof(text));
    if (result == ESP_ERR_NOT_FOUND) {
        return true;
    }
    const char *p = text;
    uint64_t number;
    if (result != ESP_OK || !read_number(&p, UINT32_MAX, &number) || *p) {
        return false;
    }
    *output = (uint32_t)number;
    return true;
}

static bool read_text(httpd_req_t *http, char *text, size_t capacity)
{
    size_t size = http->content_len;
    if (!size || size >= capacity || !passport_http_receive(http, text, size) || memchr(text, 0, size)) {
        return false;
    }
    text[size] = '\0';
    return true;
}

static esp_err_t json(httpd_req_t *http, const char *body)
{
    httpd_resp_set_type(http, "application/json");
    return httpd_resp_sendstr(http, body);
}

static bool read_civil_time(const char *text, bool date_only, uint32_t *stamp)
{
    const char *shape = date_only ? "0000-00-00" : "0000-00-00T00:00:00";
    size_t length = strlen(shape);
    if (strlen(text) != length) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        bool matches = shape[i] == '0' ? text[i] >= '0' && text[i] <= '9' : text[i] == shape[i];
        if (!matches) {
            return false;
        }
    }
    movement_date_t date = {
        .year = atoi(text), .month = atoi(text + 5), .day = atoi(text + 8),
    };
    if (!date_only) {
        date.hour = atoi(text + 11);
        date.minute = atoi(text + 14);
        date.second = atoi(text + 17);
    }
    return movement_date_encode(date, stamp);
}

static bool record_query(httpd_req_t *http, feeding_web_request_t *request, bool api)
{
    request->input.list.day = UINT32_MAX;
    request->input.list.type = FEED_TYPE_COUNT;
    char query[64] = {0};
    if (!query_string(http, query, sizeof(query)) ||
        !query_number(query, "type", &request->input.list.type) || request->input.list.type > FEED_TYPE_COUNT ||
        !query_number(query, "page", &request->input.list.page)) {
        return false;
    }
    if (api) {
        char date[sizeof("2020-01-01")];
        esp_err_t status = httpd_query_key_value(query, "date", date, sizeof(date));
        if (status == ESP_ERR_NOT_FOUND) {
            return true;
        }
        uint32_t stamp;
        if (status != ESP_OK || !read_civil_time(date, true, &stamp)) {
            return false;
        }
        request->input.list.day = stamp / MOVEMENT_DAY;
        return true;
    }
    return query_number(query, "day", &request->input.list.day) &&
           (request->input.list.day == UINT32_MAX ||
            (request->input.list.day <= UINT32_MAX / MOVEMENT_DAY &&
             movement_stamp_valid(request->input.list.day * MOVEMENT_DAY)));
}

static esp_err_t legacy_records_json(httpd_req_t *http, const feeding_web_request_t *request)
{
    const feeding_record_page_t *page = &request->output.list.records;
    char body[90 + FEEDING_WEB_PAGE_SIZE * sizeof(",[\"18446744073709551615\",4294967295,5,999,7,1024]")];
    size_t used = snprintf(body, sizeof(body),
        "{\"page\":%u,\"total\":%u,\"pageSize\":%u,\"revision\":%" PRIu32 ",\"entries\":[",
        page->page, page->total, (unsigned)FEEDING_WEB_PAGE_SIZE, request->output.list.revision);
    for (unsigned i = 0; i < page->count; ++i) {
        const feeding_record_row_t *row = &page->rows[i];
        used += snprintf(body + used, sizeof(body) - used, "%s[\"%" PRIu64 "\",%" PRIu32 ",%u,%u,%u,%u]",
                         i ? "," : "", row->record.id, row->record.stamp, row->record.type,
                         row->record.ml, row->record.flags, row->ordinal);
    }
    snprintf(body + used, sizeof(body) - used, "]}");
    return json(http, body);
}

enum { JSON_TIME_SIZE = 32 };

static void json_time(char text[JSON_TIME_SIZE], uint32_t stamp, bool valid)
{
    if (!valid) {
        strcpy(text, "null");
        return;
    }
    movement_date_t date = movement_date_decode(stamp);
    snprintf(text, JSON_TIME_SIZE, "\"%04d-%02d-%02dT%02d:%02d:%02d\"",
             date.year, date.month, date.day, date.hour, date.minute, date.second);
}

static esp_err_t api_records_json(httpd_req_t *http, const feeding_web_request_t *request)
{
    const feeding_record_page_t *page = &request->output.list.records;
    char chunk[256], time[JSON_TIME_SIZE], edited[JSON_TIME_SIZE];
    json_time(time, request->output.list.now, request->output.list.clock_ready);
    snprintf(chunk, sizeof(chunk), "{\"page\":%u,\"pageSize\":%u,\"total\":%u,\"revision\":%" PRIu32
             ",\"deviceTime\":%s,\"records\":[", page->page, (unsigned)FEEDING_WEB_PAGE_SIZE,
             page->total, request->output.list.revision, time);
    httpd_resp_set_type(http, "application/json");
    esp_err_t result = httpd_resp_sendstr_chunk(http, chunk);
    for (unsigned i = 0; result == ESP_OK && i < page->count; ++i) {
        const feeding_record_row_t *row = &page->rows[i];
        feeding_record_t record = row->record;
        char amount[sizeof("65535")] = "null";
        if (record.ml) {
            snprintf(amount, sizeof(amount), "%u", record.ml);
        }
        json_time(time, record.stamp, true);
        json_time(edited, record.edited_at ? record.edited_at - 1 : 0, record.edited_at != 0);
        snprintf(chunk, sizeof(chunk), "%s{\"id\":\"%" PRIu64 "\",\"time\":%s,\"type\":%u,\"ml\":%s,"
                 "\"ordinal\":%u,\"typeConfirmed\":%s,\"amountConfirmed\":%s,\"defaults\":%s,\"editedAt\":%s}",
                 i ? "," : "", record.id, time, record.type, amount, row->ordinal,
                 record.flags & FEED_RECORD_TYPE_CONFIRMED ? "true" : "false",
                 record.flags & FEED_RECORD_AMOUNT_CONFIRMED ? "true" : "false",
                 record.flags & FEED_RECORD_DEFAULTS ? "true" : "false", edited);
        result = httpd_resp_sendstr_chunk(http, chunk);
    }
    if (result == ESP_OK) {
        result = httpd_resp_sendstr_chunk(http, "]}");
    }
    return result == ESP_OK ? httpd_resp_sendstr_chunk(http, NULL) : result;
}

static esp_err_t list_records(httpd_req_t *http)
{
    if (!passport_http_check(http)) {
        return ESP_FAIL;
    }
    bool api = !strncmp(http->uri, "/api/", sizeof("/api/") - 1);
    feeding_web_request_t request = {.action = FEED_WEB_LIST};
    if (!record_query(http, &request, api)) {
        return send_error(http, FEED_WEB_INVALID);
    }
    feeding_web_result_t result = submit(&request);
    if (result != FEED_WEB_OK) {
        return send_error(http, result);
    }
    return api ? api_records_json(http, &request) : legacy_records_json(http, &request);
}

static esp_err_t change_record(httpd_req_t *http)
{
    if (!passport_http_check(http)) {
        return ESP_FAIL;
    }
    char text[sizeof("4294967295:18446744073709551615:4294967295")];
    const char *p = text;
    uint64_t revision, id, stamp = 0;
    if (!read_text(http, text, sizeof(text)) || !read_number(&p, UINT32_MAX, &revision) ||
        *p++ != ':' || !read_number(&p, UINT64_MAX, &id) || !id) {
        return send_error(http, FEED_WEB_INVALID);
    }
    bool edit = *p == ':';
    if (edit) {
        ++p;
        if (!read_number(&p, UINT32_MAX, &stamp) || !movement_stamp_valid((uint32_t)stamp)) {
            return send_error(http, FEED_WEB_INVALID);
        }
    }
    if (*p) {
        return send_error(http, FEED_WEB_INVALID);
    }
    feeding_web_request_t request = {
        .action = edit ? FEED_WEB_EDIT : FEED_WEB_DELETE,
        .input.change = {.id = id, .revision = (uint32_t)revision, .stamp = (uint32_t)stamp,
                         .fields = edit ? FEED_WEB_FIELD_TIME : 0},
    };
    feeding_web_result_t result = submit(&request);
    return result == FEED_WEB_OK ? httpd_resp_sendstr(http, "") : send_error(http, result);
}

static bool json_number(const cJSON *item, uint32_t maximum, uint32_t *value)
{
    if (!cJSON_IsNumber(item) || !(item->valuedouble >= 0 && item->valuedouble <= maximum)) {
        return false;
    }
    *value = (uint32_t)item->valuedouble;
    return item->valuedouble == *value;
}

static bool request_record_json(const cJSON *body, feeding_web_request_t *request)
{
    if (!cJSON_IsObject(body)) {
        return false;
    }
    const cJSON *rev = cJSON_GetObjectItemCaseSensitive(body, "revision");
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(body, "id");
    const cJSON *time = cJSON_GetObjectItemCaseSensitive(body, "time");
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(body, "type");
    const cJSON *ml = cJSON_GetObjectItemCaseSensitive(body, "ml");
    int members = 1 + (id != NULL) + (time != NULL) + (type != NULL) + (ml != NULL);
    if (!json_number(rev, UINT32_MAX, &request->input.change.revision) || cJSON_GetArraySize(body) != members) {
        return false;
    }
    if (request->action == FEED_WEB_ADD) {
        if (id) {
            return false;
        }
    } else {
        if (!cJSON_IsString(id)) {
            return false;
        }
        const char *value = id->valuestring;
        if (!read_number(&value, UINT64_MAX, &request->input.change.id) || *value || !request->input.change.id) {
            return false;
        }
    }
    if (request->action == FEED_WEB_DELETE) {
        return !time && !type && !ml;
    }
    if (time) {
        if (!cJSON_IsString(time) || !read_civil_time(time->valuestring, false, &request->input.change.stamp)) {
            return false;
        }
        request->input.change.fields |= FEED_WEB_FIELD_TIME;
    }
    if (type) {
        uint32_t value;
        if (!json_number(type, FEED_TYPE_COUNT - 1, &value)) {
            return false;
        }
        request->input.change.type = (uint8_t)value;
        request->input.change.fields |= FEED_WEB_FIELD_TYPE;
    }
    if (ml) {
        uint32_t value = 0;
        if (!cJSON_IsNull(ml) && !json_number(ml, FEEDING_MAX_ML, &value)) {
            return false;
        }
        request->input.change.ml = (uint16_t)value;
        request->input.change.fields |= FEED_WEB_FIELD_ML;
    }
    return request->action == FEED_WEB_ADD || request->input.change.fields;
}

static esp_err_t api_change_record(httpd_req_t *http)
{
    if (!passport_http_check(http)) {
        return ESP_FAIL;
    }
    feeding_web_request_t request = {
        .action = http->method == HTTP_POST ? FEED_WEB_ADD : http->method == HTTP_PATCH ? FEED_WEB_EDIT : FEED_WEB_DELETE,
    };
    char text[256];
    if (!read_text(http, text, sizeof(text))) {
        return send_error(http, FEED_WEB_INVALID);
    }
    // Keep parsing shallow on the HTTP stack and prevent embedded NULs in C strings.
    const char *object = strchr(text, '{');
    if (!object || strchr(object + 1, '{') || strchr(text, '[') || strstr(text, "\\u0000")) {
        return send_error(http, FEED_WEB_INVALID);
    }
    cJSON *body = cJSON_ParseWithLengthOpts(text, http->content_len + 1, NULL, true);
    bool valid = request_record_json(body, &request);
    cJSON_Delete(body);
    if (!valid) {
        return send_error(http, FEED_WEB_INVALID);
    }
    feeding_web_result_t result = submit(&request);
    if (result != FEED_WEB_OK) {
        return send_error(http, result);
    }
    if (request.action == FEED_WEB_ADD) {
        httpd_resp_set_status(http, "201 Created");
    }
    char reply[80];
    snprintf(reply, sizeof(reply), "{\"id\":\"%" PRIu64 "\",\"revision\":%" PRIu32 "}",
             request.output.change.id, request.output.change.revision);
    return json(http, reply);
}

static esp_err_t download_backup(httpd_req_t *http)
{
    if (!passport_http_check(http)) {
        return ESP_FAIL;
    }
    feeding_web_request_t request = {.action = FEED_WEB_DOWNLOAD};
    feeding_web_result_t result = submit(&request);
    if (result != FEED_WEB_OK) {
        return send_error(http, result);
    }
    httpd_resp_set_type(http, "application/octet-stream");
    httpd_resp_set_hdr(http, "Content-Disposition", "attachment; filename=passport-wn.wnbak");
    esp_err_t error = httpd_resp_send(http, (const char *)request.file, request.size);
    free(request.file);
    return error;
}

static esp_err_t json_preview(httpd_req_t *http, const feeding_import_preview_t *preview)
{
    static const char *const states[] = {"idle", "ready", "unchanged", "saved", "cancelled"};
    const feeding_import_t *report = &preview->report;
    char body[344 + FEEDING_WEB_PAGE_SIZE * sizeof(",[4294967295,5,999,7]")];
    size_t used = snprintf(body, sizeof(body),
        "{\"state\":\"%s\",\"ticket\":%" PRIu32 ",\"additions\":%u,\"uncertain\":%u,\"retained\":%u,"
        "\"changed\":%u,\"freeSlots\":%u,\"typeConfirmed\":%u,\"amountConfirmed\":%u,"
        "\"reviewTypeConfirmed\":%u,\"reviewAmountConfirmed\":%u,\"added\":%u,\"page\":%u,"
        "\"pageSize\":%u,\"review\":[",
        states[preview->state], preview->ticket, report->additions, report->uncertain, report->retained,
        report->changed, report->available, report->type_confirmed, report->amount_confirmed,
        report->review_type_confirmed, report->review_amount_confirmed, preview->added, preview->page,
        (unsigned)FEEDING_WEB_PAGE_SIZE);
    for (unsigned i = 0; i < preview->count; ++i) {
        const feeding_record_t *record = &preview->review[i];
        used += snprintf(body + used, sizeof(body) - used, "%s[%" PRIu32 ",%u,%u,%u]",
                         i ? "," : "", record->stamp, record->type, record->ml, record->flags);
    }
    snprintf(body + used, sizeof(body) - used, "]}");
    return json(http, body);
}

static esp_err_t import_status(httpd_req_t *http)
{
    if (!passport_http_check(http)) {
        return ESP_FAIL;
    }
    feeding_web_request_t request = {.action = FEED_WEB_IMPORT_STATUS};
    char query[32] = {0};
    if (!query_string(http, query, sizeof(query)) || !query_number(query, "page", &request.input.restore.page)) {
        return send_error(http, FEED_WEB_INVALID);
    }
    feeding_web_result_t result = submit(&request);
    return result == FEED_WEB_OK ? json_preview(http, &request.output.restore) : send_error(http, result);
}

static esp_err_t check_backup(httpd_req_t *http)
{
    if (!passport_http_check(http)) {
        return ESP_FAIL;
    }
    if (http->content_len > FEED_BACKUP_MAX) {
        return send_error(http, FEED_WEB_FULL);
    }
    if (http->content_len < FEED_BACKUP_HEADER) {
        return passport_http_error(http, "400 Bad Request", "备份文件不完整"); // glyph-check: ignore
    }
    feeding_web_request_t request = {.action = FEED_WEB_IMPORT_STATUS};
    feeding_web_result_t result = submit(&request);
    if (result != FEED_WEB_OK) {
        return send_error(http, result);
    }
    if (request.output.restore.state == FEED_IMPORT_READY) {
        return send_error(http, FEED_WEB_PENDING);
    }
    request.file = malloc(http->content_len);
    if (!request.file) {
        return send_error(http, FEED_WEB_MEMORY);
    }
    if (!passport_http_receive(http, (char *)request.file, http->content_len)) {
        free(request.file);
        return passport_http_error(http, "408 Request Timeout", "备份未收完整，请重试"); // glyph-check: ignore
    }
    if (!feeding_backup_read(request.file, http->content_len, &request.file_count)) {
        free(request.file);
        return passport_http_error(http, "400 Bad Request", "喂奶备份格式有误或文件已损坏"); // glyph-check: ignore
    }
    request.action = FEED_WEB_CHECK_BACKUP;
    result = submit(&request);
    free(request.file);
    return result == FEED_WEB_OK ? json_preview(http, &request.output.restore) : send_error(http, result);
}

static esp_err_t act_on_import(httpd_req_t *http)
{
    if (!passport_http_check(http)) {
        return ESP_FAIL;
    }
    char text[sizeof("a:4294967295")];
    if (!read_text(http, text, sizeof(text)) || (text[0] != 'a' && text[0] != 's' && text[0] != 'c') ||
        text[1] != ':') {
        return send_error(http, FEED_WEB_INVALID);
    }
    const char *p = text + 2;
    uint64_t ticket;
    if (!read_number(&p, UINT32_MAX, &ticket) || *p) {
        return send_error(http, FEED_WEB_INVALID);
    }
    feeding_web_request_t request = {
        .action = text[0] == 'c' ? FEED_WEB_CANCEL : FEED_WEB_CONFIRM,
        .input.restore = {.ticket = (uint32_t)ticket, .include_uncertain = text[0] == 'a'},
    };
    feeding_web_result_t result = submit(&request);
    return result == FEED_WEB_OK ? json_preview(http, &request.output.restore) : send_error(http, result);
}

static bool sync_clock(movement_clock_sample_t sample)
{
    feeding_web_request_t request = {.action = FEED_WEB_CLOCK, .input.clock = sample};
    return submit(&request) == FEED_WEB_OK;
}

esp_err_t feeding_transfer_start(bool needs_clock, char ssid[MOVEMENT_TRANSFER_SSID_SIZE])
{
    static const httpd_uri_t routes[] = {
        {.uri = "/records", .method = HTTP_GET, .handler = list_records},
        {.uri = "/records", .method = HTTP_POST, .handler = change_record},
        {.uri = "/api/records", .method = HTTP_GET, .handler = list_records},
        {.uri = "/api/records", .method = HTTP_POST, .handler = api_change_record},
        {.uri = "/api/records", .method = HTTP_PATCH, .handler = api_change_record},
        {.uri = "/api/records", .method = HTTP_DELETE, .handler = api_change_record},
        {.uri = "/backup", .method = HTTP_GET, .handler = download_backup},
        {.uri = "/restore", .method = HTTP_GET, .handler = import_status},
        {.uri = "/restore", .method = HTTP_POST, .handler = check_backup},
        {.uri = "/restore/action", .method = HTTP_POST, .handler = act_on_import},
    };
    const passport_transfer_options_t options = {
        .page = feeding_transfer_page, .ssid_prefix = "WN-Data",
        .routes = routes, .route_count = sizeof(routes) / sizeof(routes[0]), .sync_clock = sync_clock,
    };
    if (!s_done) {
        s_done = xSemaphoreCreateBinaryStatic(&s_done_buffer);
    }
    if (!s_done) {
        return ESP_ERR_NO_MEM;
    }
    atomic_store(&s_request, NULL);
    return passport_transfer_start(&options, needs_clock, ssid);
}
