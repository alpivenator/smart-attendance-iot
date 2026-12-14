#include <Arduino.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_wifi.h>

#include "camera_settings.h"
#include "device_api.h"
#include "device_runtime.h"

#if __has_include("wifi_config.h")
#include "wifi_config.h"
#else
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#endif

// AI Thinker pin map from Espressif's CameraWebServer example.
constexpr int kPwdn = 32, kXclk = 0, kSiod = 26, kSioc = 27;
constexpr int kY9 = 35, kY8 = 34, kY7 = 39, kY6 = 36;
constexpr int kY5 = 21, kY4 = 19, kY3 = 18, kY2 = 5;
constexpr int kVsync = 25, kHref = 23, kPclk = 22;

httpd_handle_t api_server = nullptr;
httpd_handle_t stream_server = nullptr;
unsigned long last_wifi_attempt = 0;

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
  if (!psramFound()) {
    Serial.println("PSRAM required for autonomous vision");
    return;
  }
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
  config.frame_size = CAMERA_FRAME_SIZE;
  config.jpeg_quality = CAMERA_JPEG_QUALITY;
  config.fb_count = 2;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t result = esp_camera_init(&config);
  if (result != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x\n", result);
    return;
  }
  if (!start_camera_runtime()) {
    Serial.println("Camera runtime allocation failed");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  connect_wifi();
}

void loop() {
  if (!g_vision) {
    delay(1000);
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    if ((!api_server || !stream_server) && start_device_servers(&api_server, &stream_server)) {
      WiFi.setSleep(false);
      esp_wifi_set_ps(WIFI_PS_NONE);
      Serial.print("Diagnostic: http://");
      Serial.print(WiFi.localIP());
      Serial.println("/api/v1/debug");
      Serial.print("Stream: http://");
      Serial.print(WiFi.localIP());
      Serial.println(":81/stream");
    }
  } else {
    if (api_server) {
      httpd_stop(api_server);
      api_server = nullptr;
    }
    if (stream_server) {
      httpd_stop(stream_server);
      stream_server = nullptr;
    }
    if (strlen(WIFI_SSID) && millis() - last_wifi_attempt >= WIFI_RETRY_INTERVAL_MS)
      connect_wifi();
  }
  delay(250);
}
