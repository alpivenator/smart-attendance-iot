#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <esp_http_server.h>

bool start_device_servers(httpd_handle_t *api_server, httpd_handle_t *stream_server);
