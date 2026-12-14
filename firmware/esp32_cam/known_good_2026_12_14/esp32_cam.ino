#include <Arduino.h>
#include <WiFi.h>
#include "esp_camera.h"
#include "esp_http_server.h"
#include "camera_settings.h"

#if __has_include("wifi_config.h")
#include "wifi_config.h"
#else
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#endif

// AI Thinker pin map from Espressif's CameraWebServer example.
constexpr int kPwdn = 32;
constexpr int kXclk = 0;
constexpr int kSiod = 26;
constexpr int kSioc = 27;
constexpr int kY9 = 35;
constexpr int kY8 = 34;
constexpr int kY7 = 39;
constexpr int kY6 = 36;
constexpr int kY5 = 21;
constexpr int kY4 = 19;
constexpr int kY3 = 18;
constexpr int kY2 = 5;
constexpr int kVsync = 25;
constexpr int kHref = 23;
constexpr int kPclk = 22;

constexpr int kFlashLed = 4;
httpd_handle_t capture_server = nullptr;
httpd_handle_t stream_server = nullptr;
unsigned long last_wifi_attempt = 0;

esp_err_t stream_handler(httpd_req_t *request) {
  static const char *content_type = "multipart/x-mixed-replace;boundary=frame";
  static const char *boundary = "\r\n--frame\r\n";
  if (httpd_resp_set_type(request, content_type) != ESP_OK) return ESP_FAIL;

  const bool flash = request->user_ctx != nullptr;
  if (flash) digitalWrite(kFlashLed, HIGH);
  const unsigned long flash_started = millis();
  esp_err_t result = ESP_OK;

  while (WiFi.status() == WL_CONNECTED) {
    if (flash && millis() - flash_started >= 30000) break;
    camera_fb_t *frame = esp_camera_fb_get();
    if (!frame) {
      result = ESP_FAIL;
      break;
    }

    char header[96];
    int header_size = snprintf(header, sizeof(header),
                               "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                               static_cast<unsigned>(frame->len));
    result = httpd_resp_send_chunk(request, boundary, strlen(boundary));
    if (result == ESP_OK) result = httpd_resp_send_chunk(request, header, header_size);
    if (result == ESP_OK) {
      result = httpd_resp_send_chunk(request,
                                     reinterpret_cast<const char *>(frame->buf), frame->len);
    }
    esp_camera_fb_return(frame);
    if (result != ESP_OK) break;
    delay(1);
  }
  if (flash) digitalWrite(kFlashLed, LOW);
  return result;
}

esp_err_t capture_handler(httpd_req_t *request) {
  const bool flash = request->user_ctx != nullptr;
  if (flash) {
    digitalWrite(kFlashLed, HIGH);
    delay(200);
  }
  camera_fb_t *frame = esp_camera_fb_get();
  if (flash) digitalWrite(kFlashLed, LOW);
  if (!frame) return ESP_FAIL;
  httpd_resp_set_type(request, "image/jpeg");
  esp_err_t result = httpd_resp_send(request,
                                      reinterpret_cast<const char *>(frame->buf), frame->len);
  esp_camera_fb_return(frame);
  return result;
}

void start_servers() {
  httpd_config_t capture_config = HTTPD_DEFAULT_CONFIG();
  capture_config.server_port = 80;
  capture_config.send_wait_timeout = 2;
  if (!capture_server && httpd_start(&capture_server, &capture_config) != ESP_OK) {
    Serial.println("Capture server start failed");
    return;
  }
  httpd_uri_t capture_uri = {};
  capture_uri.uri = "/capture";
  capture_uri.method = HTTP_GET;
  capture_uri.handler = capture_handler;
  httpd_register_uri_handler(capture_server, &capture_uri);

  httpd_uri_t flash_capture_uri = capture_uri;
  flash_capture_uri.uri = "/capture-flash";
  flash_capture_uri.user_ctx = capture_server;
  httpd_register_uri_handler(capture_server, &flash_capture_uri);

  httpd_config_t stream_config = HTTPD_DEFAULT_CONFIG();
  stream_config.server_port = 81;
  stream_config.ctrl_port += 1;
  stream_config.send_wait_timeout = 2;
  if (httpd_start(&stream_server, &stream_config) != ESP_OK) {
    Serial.println("Stream server start failed");
    return;
  }
  httpd_uri_t stream_uri = {};
  stream_uri.uri = "/stream";
  stream_uri.method = HTTP_GET;
  stream_uri.handler = stream_handler;
  httpd_register_uri_handler(stream_server, &stream_uri);

  httpd_uri_t flash_stream_uri = stream_uri;
  flash_stream_uri.uri = "/stream-flash";
  flash_stream_uri.user_ctx = stream_server;
  httpd_register_uri_handler(stream_server, &flash_stream_uri);
}

void connect_wifi() {
  if (strlen(WIFI_SSID) == 0) {
    Serial.println("Missing local wifi_config.h; Wi-Fi disabled");
    return;
  }
  last_wifi_attempt = millis();
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.println("Connecting to Wi-Fi");
}

void setup() {
  Serial.begin(115200);
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = kY2;
  config.pin_d1 = kY3;
  config.pin_d2 = kY4;
  config.pin_d3 = kY5;
  config.pin_d4 = kY6;
  config.pin_d5 = kY7;
  config.pin_d6 = kY8;
  config.pin_d7 = kY9;
  config.pin_xclk = kXclk;
  config.pin_pclk = kPclk;
  config.pin_vsync = kVsync;
  config.pin_href = kHref;
  config.pin_sccb_sda = kSiod;
  config.pin_sccb_scl = kSioc;
  config.pin_pwdn = kPwdn;
  config.pin_reset = -1;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = psramFound() ? CAMERA_FRAME_SIZE : FRAMESIZE_QVGA;
  config.jpeg_quality = CAMERA_JPEG_QUALITY;
  config.fb_count = psramFound() ? 2 : 1;
  config.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t result = esp_camera_init(&config);
  if (result != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x\n", result);
    return;
  }
  pinMode(kFlashLed, OUTPUT);
  digitalWrite(kFlashLed, LOW);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  connect_wifi();
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!capture_server || !stream_server) {
      start_servers();
      Serial.print("Capture: http://");
      Serial.print(WiFi.localIP());
      Serial.println("/capture");
      Serial.print("Stream: http://");
      Serial.print(WiFi.localIP());
      Serial.println(":81/stream");
    }
  } else {
    if (capture_server) {
      httpd_stop(capture_server);
      capture_server = nullptr;
    }
    if (stream_server) {
      httpd_stop(stream_server);
      stream_server = nullptr;
    }
    if (strlen(WIFI_SSID) != 0 && millis() - last_wifi_attempt >= WIFI_RETRY_INTERVAL_MS) {
      connect_wifi();
    }
  }
  delay(250);
}
