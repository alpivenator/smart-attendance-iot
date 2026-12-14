#include "device_api.h"

#include <Arduino.h>
#include <WiFi.h>
#include <cJSON.h>
#include <esp_heap_caps.h>
#include <img_converters.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "camera_settings.h"
#include "device_runtime.h"
#include "diagnostic_page.h"
#ifdef HYBRID_TINYML
#include "person_verifier.h"
#endif

namespace {

constexpr int kLogCapacity = 16;
constexpr size_t kDebugStateCapacity = 16 * 1024;

struct RequestLog {
  char method[8], path[48];
  uint16_t status;
  uint32_t elapsed_ms;
};
RequestLog request_log[kLogCapacity] = {};
uint8_t log_start = 0, log_count = 0;
SemaphoreHandle_t log_mutex = nullptr;
uint8_t *mask_copy_buf = nullptr;
uint8_t *stream_frame_buf = nullptr;
char *debug_state_buf = nullptr;

class JsonWriter {
 public:
  JsonWriter(char *buffer, size_t capacity) : buffer_(buffer), capacity_(capacity) { buffer_[0] = 0; }
  bool append(const char *format, ...) {
    if (!valid_ || used_ >= capacity_) return false;
    va_list args;
    va_start(args, format);
    int written = vsnprintf(buffer_ + used_, capacity_ - used_, format, args);
    va_end(args);
    if (written < 0 || static_cast<size_t>(written) >= capacity_ - used_) {
      valid_ = false;
      return false;
    }
    used_ += written;
    return true;
  }
  bool valid() const { return valid_; }
  const char *data() const { return buffer_; }

 private:
  char *buffer_;
  size_t capacity_, used_ = 0;
  bool valid_ = true;
};

void common_headers(httpd_req_t *request) {
  httpd_resp_set_hdr(request, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(request, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  httpd_resp_set_hdr(request, "Access-Control-Allow-Headers", "Content-Type");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
}

esp_err_t json_response(httpd_req_t *request, int status, const char *body) {
  char code[32];
  snprintf(code, sizeof(code), "%d %s", status,
           status == 200 ? "OK" : status == 202 ? "Accepted" : status == 400 ? "Bad Request" :
           status == 410 ? "Gone" : status == 413 ? "Content Too Large" :
           status == 503 ? "Service Unavailable" : "Internal Server Error");
  httpd_resp_set_status(request, code);
  httpd_resp_set_type(request, "application/json");
  common_headers(request);
  return httpd_resp_send(request, body, HTTPD_RESP_USE_STRLEN);
}

esp_err_t error_response(httpd_req_t *request, int status, const char *code, const char *message) {
  char body[200];
  snprintf(body, sizeof(body), "{\"error\":{\"code\":\"%s\",\"message\":\"%s\"}}", code, message);
  return json_response(request, status, body);
}

class RequestScope {
 public:
  explicit RequestScope(httpd_req_t *request) : request_(request), started_(millis()) {}
  ~RequestScope() {
    if (!log_mutex) return;
    RequestLog item = {};
    snprintf(item.method, sizeof(item.method), "%s",
             request_->method == HTTP_POST ? "POST" : request_->method == HTTP_OPTIONS ? "OPTIONS" : "GET");
    snprintf(item.path, sizeof(item.path), "%.*s", static_cast<int>(sizeof(item.path) - 1), request_->uri);
    item.status = status;
    item.elapsed_ms = millis() - started_;
    xSemaphoreTake(log_mutex, portMAX_DELAY);
    int slot = (log_start + log_count) % kLogCapacity;
    if (log_count == kLogCapacity) {
      slot = log_start;
      log_start = (log_start + 1) % kLogCapacity;
    } else {
      ++log_count;
    }
    request_log[slot] = item;
    xSemaphoreGive(log_mutex);
    Serial.printf("HTTP %s %s %u %lums\n", item.method, item.path, item.status,
                  static_cast<unsigned long>(item.elapsed_ms));
  }
  uint16_t status = 200;

 private:
  httpd_req_t *request_;
  uint32_t started_;
};

bool query_after_id(httpd_req_t *request, uint32_t *value, bool *specified) {
  *specified = false;
  *value = 0;
  char query[64], parameter[32];
  size_t length = httpd_req_get_url_query_len(request);
  if (!length) return true;
  if (length >= sizeof(query) || httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK ||
      httpd_query_key_value(query, "after_id", parameter, sizeof(parameter)) != ESP_OK) return false;
  char *end = nullptr;
  unsigned long parsed = strtoul(parameter, &end, 10);
  if (!parameter[0] || *end || parsed > UINT32_MAX) return false;
  *value = parsed;
  *specified = true;
  return true;
}

void write_status_locked(JsonWriter &out) {
  out.append("{\"device_id\":\"%s\",\"boot_session_id\":\"%s\",\"processing_device\":\"ESP32\","
             "\"wifi_connected\":%s,\"ip\":\"%s\",\"calibrated\":%s,\"calibration_frames\":%u,"
             "\"calibration_progress\":%u,\"frame_id\":%lu,\"uptime_ms\":%lu}",
             DEVICE_ID, g_boot_session_id, WiFi.status() == WL_CONNECTED ? "true" : "false",
             WiFi.localIP().toString().c_str(), g_vision->calibrated() ? "true" : "false",
             g_vision->config().calibration_frames, g_vision->calibration_count(),
             static_cast<unsigned long>(g_vision->frame_id()), static_cast<unsigned long>(millis()));
}

void write_occupancy_locked(JsonWriter &out) {
#ifdef HYBRID_TINYML
  const bool model_ready = person_inference_stats().ready;
  const bool verify_active = model_ready && g_vision->config().verification_enabled;
  out.append("{\"device_id\":\"%s\",\"boot_session_id\":\"%s\",\"initial_occupancy\":%ld,"
             "\"entries\":%lu,\"exits\":%lu,\"raw_object_entries\":%lu,\"raw_object_exits\":%lu,"
             "\"confirmed_person_entries\":%lu,\"confirmed_person_exits\":%lu,"
             "\"rejected_crossings\":%lu,\"uncertain_crossings\":%lu,"
             "\"pending_verifications\":%lu,\"expired_verifications\":%lu,"
             "\"verified_occupancy\":%ld,\"verification_enabled\":%s,\"model_ready\":%s,"
             "\"processing_device\":\"esp32\",\"candidate_entries\":%u,\"candidate_exits\":%u,"
             "\"estimated_occupancy\":%ld,\"active_tracks\":%u,\"validation_status\":\"%s\","
             "\"consistent\":%s,\"uptime_ms\":%lu}",
             DEVICE_ID, g_boot_session_id, static_cast<long>(g_vision->config().initial_occupancy),
             static_cast<unsigned long>(g_vision->entries()), static_cast<unsigned long>(g_vision->exits()),
             static_cast<unsigned long>(g_vision->entries()), static_cast<unsigned long>(g_vision->exits()),
             static_cast<unsigned long>(g_vision->confirmed_person_entries()),
             static_cast<unsigned long>(g_vision->confirmed_person_exits()),
             static_cast<unsigned long>(g_vision->rejected_crossings()),
             static_cast<unsigned long>(g_vision->uncertain_crossings()),
             static_cast<unsigned long>(g_vision->pending_verifications()),
             static_cast<unsigned long>(g_vision->expired_verifications()),
             static_cast<long>(g_vision->verified_occupancy()),
             verify_active ? "true" : "false", model_ready ? "true" : "false",
             g_vision->candidate_entries(), g_vision->candidate_exits(),
             static_cast<long>(g_vision->occupancy()), g_vision->active_tracks(),
             verify_active ? "tinyml_verified" : "unverified",
             g_vision->consistent() ? "true" : "false", static_cast<unsigned long>(millis()));
#else
  out.append("{\"device_id\":\"%s\",\"boot_session_id\":\"%s\",\"initial_occupancy\":%ld,"
             "\"entries\":%lu,\"exits\":%lu,\"candidate_entries\":%u,\"candidate_exits\":%u,"
             "\"estimated_occupancy\":%ld,\"active_tracks\":%u,\"validation_status\":\"unverified\","
             "\"consistent\":%s,\"uptime_ms\":%lu}",
             DEVICE_ID, g_boot_session_id, static_cast<long>(g_vision->config().initial_occupancy),
             static_cast<unsigned long>(g_vision->entries()), static_cast<unsigned long>(g_vision->exits()),
             g_vision->candidate_entries(), g_vision->candidate_exits(),
             static_cast<long>(g_vision->occupancy()), g_vision->active_tracks(),
             g_vision->consistent() ? "true" : "false", static_cast<unsigned long>(millis()));
#endif
}

void write_health_locked(JsonWriter &out) {
  out.append("{\"processing_device\":\"ESP32\",\"algorithm\":\"background_subtraction\","
             "\"capture_resolution\":[320,240],\"processing_resolution\":[80,60],"
             "\"capture_fps\":%.2f,\"processing_fps\":%.2f,\"processing_latency_ms\":%.2f,"
             "\"free_heap_bytes\":%lu,\"free_psram_bytes\":%lu,\"capture_failures\":%lu,"
             "\"decode_failures\":%lu,\"oversized_frames\":%lu,\"last_frame_ms\":%lu}",
             g_stats.capture_fps, g_stats.processing_fps, g_stats.processing_latency_ms,
             static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned long>(ESP.getFreePsram()),
             static_cast<unsigned long>(g_stats.capture_failures), static_cast<unsigned long>(g_stats.decode_failures),
             static_cast<unsigned long>(g_stats.oversized_frames), static_cast<unsigned long>(g_stats.last_frame_ms));
}

void write_motion_locked(JsonWriter &out) {
  out.append("{\"frame_id\":%lu,\"foreground_pixels\":%u,\"foreground_fraction\":%.4f,"
             "\"blob_count\":%u,\"illumination_changes\":%lu,\"calibrated\":%s}",
             static_cast<unsigned long>(g_vision->frame_id()), g_vision->foreground_pixels(),
             g_vision->foreground_pixels() / static_cast<float>(vision::kPixels), g_vision->blob_count(),
             static_cast<unsigned long>(g_vision->illumination_changes()), g_vision->calibrated() ? "true" : "false");
}

void write_tracks_locked(JsonWriter &out) {
  out.append("{\"frame_id\":%lu,\"tracks\":[", static_cast<unsigned long>(g_vision->frame_id()));
  bool first = true;
  const char *direction = vision::orientation_name(g_vision->config().orientation);
  for (int i = 0; i < vision::kMaxTracks; ++i) {
    const auto &track = g_vision->tracks()[i];
    if (!track.active) continue;
    out.append("%s{\"track_id\":%lu,\"bbox\":[%.4f,%.4f,%.4f,%.4f],"
               "\"centroid\":[%.4f,%.4f],\"previous_centroid\":[%.4f,%.4f],"
               "\"velocity\":[%.4f,%.4f],\"movement_direction\":\"%s\","
               "\"state\":\"%s\",\"crossing_state\":\"%s\","
               "\"classification_state\":\"%s\",\"person_score\":%.4f,\"non_person_score\":%.4f,"
               "\"classification_source\":\"%s\",\"last_inference_ms\":%lu,"
               "\"inference_attempts\":%u,\"positive_votes\":%u,\"negative_votes\":%u,"
               "\"area_px\":%u,\"age_ms\":%lu,\"last_observed_ms\":%lu,\"visible\":%s}",
               first ? "" : ",", static_cast<unsigned long>(track.id),
               track.box.x / 80.0f, track.box.y / 60.0f, track.box.width / 80.0f, track.box.height / 60.0f,
               track.box.cx / 80.0f, track.box.cy / 60.0f,
               track.previous_x / 80.0f, track.previous_y / 60.0f,
               track.velocity_x, track.velocity_y, direction,
               vision::state_name(track.state), vision::state_name(track.state),
               vision::classification_state_name(track.classification),
               track.person_score, track.non_person_score,
               track.inference_attempts > 0 ? "esp32_tinyml" : "none",
               static_cast<unsigned long>(track.last_inference_ms),
               track.inference_attempts, track.positive_votes, track.negative_votes,
               track.box.area,
               static_cast<unsigned long>(millis() - track.first_seen_ms),
               static_cast<unsigned long>(track.last_seen_ms), track.matched ? "true" : "false");
    first = false;
  }
  out.append("]}");
}

void write_events_locked(JsonWriter &out, bool specified, uint32_t after_id, uint8_t limit) {
  uint8_t count = g_vision->event_count();
  uint32_t oldest = count ? g_vision->events()[g_vision->event_start()].id : g_vision->next_event_id();
  out.append("{\"boot_session_id\":\"%s\",\"oldest_available_id\":%lu,\"events\":[",
             g_boot_session_id, static_cast<unsigned long>(oldest));
  bool first = true;
  uint8_t start = !specified && count > limit ? count - limit : 0;
  uint8_t returned = 0;
  for (int i = start; i < count && returned < limit; ++i) {
    const auto &event = g_vision->events()[(g_vision->event_start() + i) % vision::kMaxEvents];
    if (specified && event.id <= after_id) continue;
    out.append("%s{\"device_id\":\"%s\",\"boot_session_id\":\"%s\",\"event_id\":%lu,"
               "\"track_id\":%lu,\"event_type\":\"%s\",\"direction\":\"%s\","
               "\"frame_id\":%lu,\"timestamp_ms\":%lu,\"source\":\"esp32_classical_vision\","
               "\"validation_status\":\"%s\",\"person_score\":%.4f}",
               first ? "" : ",", DEVICE_ID, g_boot_session_id, static_cast<unsigned long>(event.id),
               static_cast<unsigned long>(event.track_id),
               event.type == vision::EventType::Entry ? "ENTRY" : "EXIT",
               vision::orientation_name(event.direction), static_cast<unsigned long>(event.frame_id),
               static_cast<unsigned long>(event.timestamp_ms),
               vision::verification_status_name(event.verification),
               event.person_score);
    first = false;
    ++returned;
  }
  out.append("],\"next_event_id\":%lu}", static_cast<unsigned long>(g_vision->next_event_id()));
}

#ifdef HYBRID_TINYML
void write_inference_locked(JsonWriter &out) {
  const auto stats = person_inference_stats();
  out.append("{\"model_name\":\"visual_wake_words_person\",\"model_quantization\":\"int8\","
             "\"inference_device\":\"esp32\",\"ready\":%s,\"verification_enabled\":%s,"
             "\"inference_count\":%lu,\"inference_failures\":%lu,"
             "\"inference_latency_ms\":%lu,\"last_inference_latency_ms\":%lu,"
             "\"tensor_arena_bytes\":%lu,\"last_person_score\":%.4f,\"last_non_person_score\":%.4f,"
             "\"queue_depth\":%lu,\"dropped_jobs\":%lu,"
             "\"person_threshold\":%.3f,\"non_person_threshold\":%.3f,"
             "\"free_heap_bytes\":%lu,\"free_psram_bytes\":%lu}",
             stats.ready ? "true" : "false",
             (stats.ready && g_vision->config().verification_enabled) ? "true" : "false",
             static_cast<unsigned long>(stats.count),
             static_cast<unsigned long>(stats.failures),
             static_cast<unsigned long>(stats.last_latency_ms),
             static_cast<unsigned long>(stats.last_latency_ms),
             static_cast<unsigned long>(stats.arena_used_bytes),
             stats.last_person_score, stats.last_non_person_score,
             static_cast<unsigned long>(g_stats.inference_queue_depth),
             static_cast<unsigned long>(g_stats.dropped_inference_jobs),
             g_vision->config().person_threshold, g_vision->config().non_person_threshold,
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
}
#endif

void write_requests(JsonWriter &out) {
  out.append("{\"requests\":[");
  xSemaphoreTake(log_mutex, portMAX_DELAY);
  for (int i = 0; i < log_count; ++i) {
    const auto &item = request_log[(log_start + i) % kLogCapacity];
    out.append("%s{\"method\":\"%s\",\"endpoint\":\"%s\",\"status\":%u,\"duration_ms\":%lu}",
               i ? "," : "", item.method, item.path, item.status,
               static_cast<unsigned long>(item.elapsed_ms));
  }
  xSemaphoreGive(log_mutex);
  out.append("]}");
}

esp_err_t occupancy_handler(httpd_req_t *request) {
  RequestScope scope(request);
  char body[840];
  JsonWriter out(body, sizeof(body));
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  write_occupancy_locked(out);
  xSemaphoreGive(g_vision_mutex);
  if (!out.valid()) { scope.status = 500; return error_response(request, 500, "response_too_large", "Occupancy response exceeds buffer"); }
  return json_response(request, 200, out.data());
}

#ifdef HYBRID_TINYML
esp_err_t inference_handler(httpd_req_t *request) {
  RequestScope scope(request);
  char body[640];
  JsonWriter out(body, sizeof(body));
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  write_inference_locked(out);
  xSemaphoreGive(g_vision_mutex);
  if (!out.valid()) { scope.status = 500; return error_response(request, 500, "response_too_large", "Inference response exceeds buffer"); }
  return json_response(request, 200, out.data());
}
#endif

esp_err_t status_handler(httpd_req_t *request) {
  RequestScope scope(request);
  char body[400];
  JsonWriter out(body, sizeof(body));
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  write_status_locked(out);
  xSemaphoreGive(g_vision_mutex);
  return json_response(request, 200, out.data());
}

esp_err_t health_handler(httpd_req_t *request) {
  RequestScope scope(request);
  char body[460];
  JsonWriter out(body, sizeof(body));
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  write_health_locked(out);
  xSemaphoreGive(g_vision_mutex);
  return json_response(request, 200, out.data());
}

esp_err_t motion_handler(httpd_req_t *request) {
  RequestScope scope(request);
  char body[280];
  JsonWriter out(body, sizeof(body));
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  write_motion_locked(out);
  xSemaphoreGive(g_vision_mutex);
  return json_response(request, 200, out.data());
}

esp_err_t tracks_handler(httpd_req_t *request) {
  RequestScope scope(request);
  if (!debug_state_buf) { scope.status = 503; return error_response(request, 503, "no_memory", "Track buffer unavailable"); }
  JsonWriter output(debug_state_buf, kDebugStateCapacity);
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  write_tracks_locked(output);
  xSemaphoreGive(g_vision_mutex);
  if (!output.valid()) { scope.status = 500; return error_response(request, 500, "response_too_large", "Track response exceeds buffer"); }
  return json_response(request, 200, output.data());
}

esp_err_t events_handler(httpd_req_t *request) {
  RequestScope scope(request);
  uint32_t after_id;
  bool specified;
  if (!query_after_id(request, &after_id, &specified)) {
    scope.status = 400;
    return error_response(request, 400, "invalid_after_id", "Use a nonnegative integer after_id");
  }
  if (!debug_state_buf) { scope.status = 503; return error_response(request, 503, "no_memory", "Event buffer unavailable"); }
  JsonWriter output(debug_state_buf, kDebugStateCapacity);
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  uint8_t count = g_vision->event_count();
  uint32_t oldest = count ? g_vision->events()[g_vision->event_start()].id : g_vision->next_event_id();
  if (specified && after_id < oldest - 1) {
    xSemaphoreGive(g_vision_mutex);
    scope.status = 410;
    char error[170];
    snprintf(error, sizeof(error), "{\"error\":{\"code\":\"events_expired\",\"oldest_available_id\":%lu}}",
             static_cast<unsigned long>(oldest));
    return json_response(request, 410, error);
  }
  write_events_locked(output, specified, after_id, 16);
  xSemaphoreGive(g_vision_mutex);
  if (!output.valid()) { scope.status = 500; return error_response(request, 500, "response_too_large", "Event response exceeds buffer"); }
  return json_response(request, 200, output.data());
}

esp_err_t debug_state_handler(httpd_req_t *request) {
  RequestScope scope(request);
  if (!debug_state_buf) { scope.status = 503; return error_response(request, 503, "no_memory", "Debug state buffer unavailable"); }
  JsonWriter out(debug_state_buf, kDebugStateCapacity);
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  out.append("{\"status\":");
  write_status_locked(out);
  out.append(",\"occupancy\":");
  write_occupancy_locked(out);
  out.append(",\"tracks\":");
  write_tracks_locked(out);
  out.append(",\"motion\":");
  write_motion_locked(out);
  out.append(",\"health\":");
  write_health_locked(out);
  out.append(",\"events\":");
  write_events_locked(out, false, 0, 10);
#ifdef HYBRID_TINYML
  out.append(",\"inference\":");
  write_inference_locked(out);
#else
  out.append(",\"inference\":null");
#endif
  xSemaphoreGive(g_vision_mutex);
  out.append(",\"requests\":");
  write_requests(out);
  out.append("}");
  if (!out.valid()) { scope.status = 500; return error_response(request, 500, "response_too_large", "Debug state exceeds buffer"); }
  return json_response(request, 200, out.data());
}

esp_err_t config_response(httpd_req_t *request) {
  char body[760];
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  vision::Config config = g_vision->config();
  xSemaphoreGive(g_vision_mutex);
  snprintf(body, sizeof(body),
           "{\"orientation\":\"%s\",\"boundary_outside\":%.3f,\"boundary_inside\":%.3f,"
           "\"roi_left\":%.3f,\"roi_top\":%.3f,\"roi_right\":%.3f,\"roi_bottom\":%.3f,"
           "\"pixel_threshold\":%u,\"min_blob_area\":%u,\"calibration_frames\":%u,"
           "\"max_track_distance_px\":%u,\"track_timeout_ms\":%lu,\"initial_occupancy\":%ld,"
           "\"verification_enabled\":%s,\"person_threshold\":%.3f,\"non_person_threshold\":%.3f,"
           "\"inference_interval_ms\":%lu,\"verification_validity_ms\":%lu,\"pending_timeout_ms\":%lu,"
           "\"min_positive_votes\":%u,\"roi_padding\":%.3f,"
           "\"capture_resolution\":[320,240],\"processing_resolution\":[80,60]}",
           vision::orientation_name(config.orientation), config.boundary_outside, config.boundary_inside,
           config.roi_left, config.roi_top, config.roi_right, config.roi_bottom,
           config.pixel_threshold, config.min_blob_area, config.calibration_frames,
           config.max_track_distance_px, static_cast<unsigned long>(config.track_timeout_ms),
           static_cast<long>(config.initial_occupancy),
           config.verification_enabled ? "true" : "false",
           config.person_threshold, config.non_person_threshold,
           static_cast<unsigned long>(config.inference_interval_ms),
           static_cast<unsigned long>(config.verification_validity_ms),
           static_cast<unsigned long>(config.pending_timeout_ms),
           config.min_positive_votes, config.roi_padding);
  return json_response(request, 200, body);
}

esp_err_t config_get_handler(httpd_req_t *request) {
  RequestScope scope(request);
  return config_response(request);
}

bool apply_config_item(vision::Config *config, const cJSON *item) {
  if (!item->string) return false;
  const char *key = item->string;
  if (strcmp(key, "orientation") == 0) {
    if (!cJSON_IsString(item)) return false;
    const char *value = item->valuestring;
    if (!strcmp(value, "LEFT_TO_RIGHT")) config->orientation = vision::Orientation::LeftToRight;
    else if (!strcmp(value, "RIGHT_TO_LEFT")) config->orientation = vision::Orientation::RightToLeft;
    else if (!strcmp(value, "TOP_TO_BOTTOM")) config->orientation = vision::Orientation::TopToBottom;
    else if (!strcmp(value, "BOTTOM_TO_TOP")) config->orientation = vision::Orientation::BottomToTop;
    else return false;
    return true;
  }
  if (strcmp(key, "verification_enabled") == 0) {
    if (!cJSON_IsBool(item)) return false;
    config->verification_enabled = cJSON_IsTrue(item);
    return true;
  }
  if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble)) return false;
  double value = item->valuedouble;
  if (!strcmp(key, "boundary_outside")) config->boundary_outside = value;
  else if (!strcmp(key, "boundary_inside")) config->boundary_inside = value;
  else if (!strcmp(key, "roi_left")) config->roi_left = value;
  else if (!strcmp(key, "roi_top")) config->roi_top = value;
  else if (!strcmp(key, "roi_right")) config->roi_right = value;
  else if (!strcmp(key, "roi_bottom")) config->roi_bottom = value;
  else if (!strcmp(key, "person_threshold")) config->person_threshold = value;
  else if (!strcmp(key, "non_person_threshold")) config->non_person_threshold = value;
  else if (!strcmp(key, "roi_padding")) config->roi_padding = value;
  else {
    if (value != floor(value) || value < 0) return false;
    if (!strcmp(key, "pixel_threshold") && value <= 255) config->pixel_threshold = value;
    else if (!strcmp(key, "min_blob_area") && value <= vision::kPixels) config->min_blob_area = value;
    else if (!strcmp(key, "calibration_frames") && value <= 100) config->calibration_frames = value;
    else if (!strcmp(key, "max_track_distance_px") && value <= 80) config->max_track_distance_px = value;
    else if (!strcmp(key, "track_timeout_ms") && value <= 10000) config->track_timeout_ms = value;
    else if (!strcmp(key, "initial_occupancy") && value <= 1000000) config->initial_occupancy = value;
    else if (!strcmp(key, "inference_interval_ms") && value <= 10000) config->inference_interval_ms = value;
    else if (!strcmp(key, "verification_validity_ms") && value <= 30000) config->verification_validity_ms = value;
    else if (!strcmp(key, "pending_timeout_ms") && value <= 15000) config->pending_timeout_ms = value;
    else if (!strcmp(key, "min_positive_votes") && value <= 5) config->min_positive_votes = value;
    else return false;
  }
  return true;
}

esp_err_t config_post_handler(httpd_req_t *request) {
  RequestScope scope(request);
  if (request->content_len == 0 || request->content_len > 1024) {
    scope.status = request->content_len > 1024 ? 413 : 400;
    return error_response(request, scope.status, "invalid_body", "Expected JSON object up to 1024 bytes");
  }
  char body[1025];
  int received = 0;
  uint32_t deadline = millis() + 3000;
  while (received < request->content_len) {
    int chunk = httpd_req_recv(request, body + received, request->content_len - received);
    if (chunk == HTTPD_SOCK_ERR_TIMEOUT && static_cast<int32_t>(deadline - millis()) > 0) continue;
    if (chunk <= 0) {
      scope.status = 400;
      return error_response(request, 400, "invalid_body", "Incomplete request body");
    }
    received += chunk;
  }
  body[received] = 0;
  cJSON *root = cJSON_ParseWithLength(body, received);
  if (!root || !cJSON_IsObject(root)) {
    cJSON_Delete(root);
    scope.status = 400;
    return error_response(request, 400, "invalid_json", "Expected JSON object");
  }
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  vision::Config candidate = g_vision->config();
  bool valid = true;
  for (const cJSON *item = root->child; item; item = item->next)
    if (!apply_config_item(&candidate, item)) { valid = false; break; }
  if (valid) valid = g_vision->set_config(candidate);
  xSemaphoreGive(g_vision_mutex);
  cJSON_Delete(root);
  if (!valid) {
    scope.status = 400;
    return error_response(request, 400, "invalid_config", "Unknown or out-of-range configuration value");
  }
  return config_response(request);
}

esp_err_t calibrate_handler(httpd_req_t *request) {
  RequestScope scope(request);
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  g_vision->calibrate();
  xSemaphoreGive(g_vision_mutex);
  scope.status = 202;
  return json_response(request, 202, "{\"status\":\"calibrating\",\"message\":\"Keep the scene empty\"}");
}

esp_err_t reset_handler(httpd_req_t *request) {
  RequestScope scope(request);
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  g_vision->reset_counts();
  xSemaphoreGive(g_vision_mutex);
  return json_response(request, 200, "{\"status\":\"reset\",\"next_event_id_preserved\":true}");
}

esp_err_t mask_handler(httpd_req_t *request) {
  RequestScope scope(request);
  if (!mask_copy_buf) { scope.status = 503; return error_response(request, 503, "no_memory", "Mask buffer unavailable"); }
  xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
  memcpy(mask_copy_buf, g_vision->mask(), vision::kPixels);
  xSemaphoreGive(g_vision_mutex);
  uint8_t *encoded = nullptr;
  size_t length = 0;
  bool converted = fmt2jpg(mask_copy_buf, vision::kPixels, vision::kWidth, vision::kHeight,
                           PIXFORMAT_GRAYSCALE, 80, &encoded, &length);
  if (!converted || !encoded) {
    scope.status = 503;
    return error_response(request, 503, "encode_failed", "Foreground mask encoding failed");
  }
  common_headers(request);
  httpd_resp_set_type(request, "image/jpeg");
  esp_err_t result = httpd_resp_send(request, reinterpret_cast<const char *>(encoded), length);
  free(encoded);
  return result;
}

esp_err_t requests_handler(httpd_req_t *request) {
  RequestScope scope(request);
  char body[1800];
  JsonWriter output(body, sizeof(body));
  write_requests(output);
  if (!output.valid()) { scope.status = 500; return error_response(request, 500, "response_too_large", "Request log exceeds buffer"); }
  return json_response(request, 200, output.data());
}

esp_err_t debug_handler(httpd_req_t *request) {
  RequestScope scope(request);
  common_headers(request);
  httpd_resp_set_type(request, "text/html; charset=utf-8");
  return httpd_resp_send(request, kDiagnosticPage, HTTPD_RESP_USE_STRLEN);
}

esp_err_t options_handler(httpd_req_t *request) {
  RequestScope scope(request);
  scope.status = 204;
  httpd_resp_set_status(request, "204 No Content");
  common_headers(request);
  return httpd_resp_send(request, nullptr, 0);
}

esp_err_t capture_handler(httpd_req_t *request) {
  RequestScope scope(request);
  bool flash = request->user_ctx != nullptr;
  uint32_t before = latest_camera_frame_id();
  if (flash) {
    request_flash(1200);
    uint32_t deadline = millis() + 900;
    while (latest_camera_frame_id() < before + 2 && static_cast<int32_t>(deadline - millis()) > 0)
      vTaskDelay(pdMS_TO_TICKS(25));
  }
  uint8_t *frame = static_cast<uint8_t *>(heap_caps_malloc(kJpegCapacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!frame) { scope.status = 503; return error_response(request, 503, "no_memory", "Frame buffer unavailable"); }
  size_t length = 0;
  uint32_t frame_id = 0;
  bool available = copy_latest_jpeg(frame, kJpegCapacity, &length, &frame_id);
  if (!available) {
    free(frame);
    scope.status = 503;
    return error_response(request, 503, "no_frame", "Camera frame unavailable");
  }
  common_headers(request);
  httpd_resp_set_type(request, "image/jpeg");
  esp_err_t result = httpd_resp_send(request, reinterpret_cast<const char *>(frame), length);
  free(frame);
  return result;
}

esp_err_t stream_handler(httpd_req_t *request) {
  RequestScope scope(request);
  const bool flash = request->user_ctx != nullptr;
  if (flash) request_flash(30000);
  if (!stream_frame_buf) { scope.status = 503; return error_response(request, 503, "no_memory", "Frame buffer unavailable"); }
  common_headers(request);
  httpd_resp_set_type(request, "multipart/x-mixed-replace;boundary=frame");
  uint32_t last_id = 0, started = millis();
  esp_err_t result = ESP_OK;
  while (WiFi.status() == WL_CONNECTED && (!flash || millis() - started < 30000)) {
    size_t length = 0;
    uint32_t frame_id = 0;
    if (!copy_latest_jpeg(stream_frame_buf, kJpegCapacity, &length, &frame_id) || frame_id == last_id) {
      vTaskDelay(pdMS_TO_TICKS(15));
      continue;
    }
    last_id = frame_id;
    char header[96];
    int header_length = snprintf(header, sizeof(header),
                                 "\r\n--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                                 static_cast<unsigned>(length));
    result = httpd_resp_send_chunk(request, header, header_length);
    if (result == ESP_OK)
      result = httpd_resp_send_chunk(request, reinterpret_cast<const char *>(stream_frame_buf), length);
    if (result != ESP_OK) break;
  }
  return result;
}

void add_route(httpd_handle_t server, const char *uri, httpd_method_t method,
               esp_err_t (*handler)(httpd_req_t *), void *context = nullptr) {
  httpd_uri_t route = {};
  route.uri = uri;
  route.method = method;
  route.handler = handler;
  route.user_ctx = context;
  esp_err_t result = httpd_register_uri_handler(server, &route);
  if (result != ESP_OK) Serial.printf("Route registration failed: %s 0x%x\n", uri, result);
}

}  // namespace

bool start_device_servers(httpd_handle_t *api_server, httpd_handle_t *stream_server) {
  if (!log_mutex) log_mutex = xSemaphoreCreateMutex();
  if (!mask_copy_buf)
    mask_copy_buf = static_cast<uint8_t *>(heap_caps_malloc(vision::kPixels, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!stream_frame_buf)
    stream_frame_buf = static_cast<uint8_t *>(heap_caps_malloc(kJpegCapacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!debug_state_buf)
    debug_state_buf = static_cast<char *>(heap_caps_malloc(kDebugStateCapacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!log_mutex || !mask_copy_buf || !stream_frame_buf || !debug_state_buf) return false;
  if (!*api_server) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.max_uri_handlers = 26;
    config.max_open_sockets = 6;
    config.stack_size = 10240;
    config.send_wait_timeout = 3;
    config.recv_wait_timeout = 3;
    config.lru_purge_enable = true;
    if (httpd_start(api_server, &config) != ESP_OK) return false;
    add_route(*api_server, "/capture", HTTP_GET, capture_handler);
    add_route(*api_server, "/capture-flash", HTTP_GET, capture_handler, *api_server);
    add_route(*api_server, "/api/v1/status", HTTP_GET, status_handler);
    add_route(*api_server, "/api/v1/occupancy", HTTP_GET, occupancy_handler);
    add_route(*api_server, "/api/v1/tracks", HTTP_GET, tracks_handler);
    add_route(*api_server, "/api/v1/events", HTTP_GET, events_handler);
    add_route(*api_server, "/api/v1/motion", HTTP_GET, motion_handler);
    add_route(*api_server, "/api/v1/health", HTTP_GET, health_handler);
#ifdef HYBRID_TINYML
    add_route(*api_server, "/api/v1/inference", HTTP_GET, inference_handler);
#endif
    add_route(*api_server, "/api/v1/config", HTTP_GET, config_get_handler);
    add_route(*api_server, "/api/v1/config", HTTP_POST, config_post_handler);
    add_route(*api_server, "/api/v1/calibrate", HTTP_POST, calibrate_handler);
    add_route(*api_server, "/api/v1/reset", HTTP_POST, reset_handler);
    add_route(*api_server, "/api/v1/mask", HTTP_GET, mask_handler);
    add_route(*api_server, "/api/v1/debug", HTTP_GET, debug_handler);
    add_route(*api_server, "/api/v1/debug/state", HTTP_GET, debug_state_handler);
    add_route(*api_server, "/api/v1/requests", HTTP_GET, requests_handler);
    add_route(*api_server, "/api/v1/config", HTTP_OPTIONS, options_handler);
    add_route(*api_server, "/api/v1/calibrate", HTTP_OPTIONS, options_handler);
    add_route(*api_server, "/api/v1/reset", HTTP_OPTIONS, options_handler);
  }
  if (!*stream_server) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 81;
    config.ctrl_port += 1;
    config.max_open_sockets = 3;
    config.stack_size = 6144;
    config.send_wait_timeout = 4;
    config.lru_purge_enable = true;
    if (httpd_start(stream_server, &config) != ESP_OK) return false;
    add_route(*stream_server, "/stream", HTTP_GET, stream_handler);
    add_route(*stream_server, "/stream-flash", HTTP_GET, stream_handler, *stream_server);
  }
  return true;
}
