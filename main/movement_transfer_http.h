#pragma once

#include "esp_http_server.h"

// Shared captive-portal request guards, called from an HTTP handler.
bool passport_http_check(httpd_req_t *request);
esp_err_t passport_http_error(httpd_req_t *request, const char *status, const char *message);
bool passport_http_receive(httpd_req_t *request, char *data, size_t size);
