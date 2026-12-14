#include "device_runtime.h"

#include <esp_heap_caps.h>
#include <esp_camera.h>
#include <freertos/queue.h>
#include <jpeg_decoder.h>
#include <cstring>
#include <new>

#include "camera_settings.h"
#ifdef HYBRID_TINYML
#include "person_verifier.h"
#endif

vision::Core *g_vision = nullptr;
SemaphoreHandle_t g_vision_mutex = nullptr;
RuntimeStats g_stats;
char g_boot_session_id[17] = {};

namespace {

constexpr int kFlashLed = 4;
SemaphoreHandle_t frame_mutex = nullptr;
uint8_t *latest_jpeg = nullptr;
size_t latest_length = 0;
uint32_t camera_frame_id = 0;
volatile uint32_t flash_until_ms = 0;
uint8_t *rgb = nullptr;
uint8_t *gray = nullptr;
uint8_t *decoder_work = nullptr;

#ifdef HYBRID_TINYML
constexpr uint8_t kJobPoolSize = 4;

struct InferenceJob {
  bool is_crossing = false;
  uint32_t event_id = 0;
  uint32_t track_id = 0;
  uint32_t frame_id = 0;
  uint32_t timestamp_ms = 0;
  vision::Blob box;
  float padding = 1.35f;
  size_t jpeg_len = 0;
  uint8_t *jpeg = nullptr;
};

InferenceJob job_pool[kJobPoolSize] = {};
QueueHandle_t free_slots_queue = nullptr;
QueueHandle_t pending_jobs_queue = nullptr;

bool prepare_inference_slot(uint8_t *out_slot, bool is_crossing, uint32_t event_id, uint32_t track_id,
                            uint32_t frame_id, uint32_t timestamp_ms, const vision::Blob &box,
                            float padding, const uint8_t *jpeg, size_t jpeg_len) {
  if (!out_slot || !free_slots_queue || !pending_jobs_queue || !jpeg || !jpeg_len || jpeg_len > kJpegCapacity)
    return false;
  uint8_t slot = 0;
  if (xQueueReceive(free_slots_queue, &slot, 0) != pdTRUE) return false;
  InferenceJob &job = job_pool[slot];
  job.is_crossing = is_crossing;
  job.event_id = event_id;
  job.track_id = track_id;
  job.frame_id = frame_id;
  job.timestamp_ms = timestamp_ms;
  job.box = box;
  job.padding = padding;
  job.jpeg_len = jpeg_len;
  memcpy(job.jpeg, jpeg, jpeg_len);
  *out_slot = slot;
  return true;
}

bool submit_inference_slot(uint8_t slot) {
  if (xQueueSend(pending_jobs_queue, &slot, 0) != pdTRUE) {
    xQueueSend(free_slots_queue, &slot, 0);
    return false;
  }
  return true;
}

void tinyml_worker(void *) {
  for (;;) {
    uint8_t slot = 0;
    if (xQueueReceive(pending_jobs_queue, &slot, portMAX_DELAY) != pdTRUE) continue;
    InferenceJob &job = job_pool[slot];
    const bool is_crossing = job.is_crossing;
    const uint32_t event_id = job.event_id;
    const uint32_t track_id = job.track_id;
    const vision::Blob box = job.box;
    const float padding = job.padding;

    float person_score = -1.0f;
    float non_person_score = -1.0f;
    const bool ok = classify_roi_jpeg(job.jpeg, job.jpeg_len, box, padding,
                                      &person_score, &non_person_score);
    // Release PSRAM slot before acquiring g_vision_mutex so camera_loop never waits on inference.
    xQueueSend(free_slots_queue, &slot, portMAX_DELAY);

    const uint32_t now_ms = millis();
    xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
    g_stats.inference_queue_depth = static_cast<uint32_t>(uxQueueMessagesWaiting(pending_jobs_queue));
    if (ok) {
      g_vision->apply_track_classification(track_id, person_score, non_person_score, now_ms);
      if (is_crossing) {
        float combined_score = person_score;
        const auto decision = g_vision->decide_crossing_verification(
            track_id, person_score, now_ms, &combined_score);
        g_vision->apply_verification(event_id, decision, combined_score);
      }
    } else {
      g_vision->apply_track_classification(track_id, -1.0f, -1.0f, now_ms);
      if (is_crossing)
        g_vision->apply_verification(event_id, vision::VerificationStatus::Uncertain, -1.0f);
    }
    xSemaphoreGive(g_vision_mutex);
    // Yield briefly so IDLE0 feeds the task watchdog cleanly under back-to-back jobs.
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
#endif

void *allocate_psram(size_t length) {
  return heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void camera_loop(void *) {
  uint32_t window_started = millis();
  uint32_t captured = 0, processed = 0;
  for (;;) {
    uint32_t started_ms = millis();
    digitalWrite(kFlashLed, static_cast<int32_t>(flash_until_ms - started_ms) > 0 ? HIGH : LOW);
    camera_fb_t *frame = esp_camera_fb_get();
    if (!frame) {
      xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
      ++g_stats.capture_failures;
      xSemaphoreGive(g_vision_mutex);
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    ++captured;
    if (frame->len <= kJpegCapacity) {
      xSemaphoreTake(frame_mutex, portMAX_DELAY);
      memcpy(latest_jpeg, frame->buf, frame->len);
      latest_length = frame->len;
      ++camera_frame_id;
      xSemaphoreGive(frame_mutex);
    } else {
      xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
      ++g_stats.oversized_frames;
      xSemaphoreGive(g_vision_mutex);
    }

    uint32_t processing_started_us = micros();
    esp_jpeg_image_cfg_t decode = {};
    decode.indata = frame->buf;
    decode.indata_size = frame->len;
    decode.outbuf = rgb;
    decode.outbuf_size = vision::kPixels * 3;
    decode.out_format = JPEG_IMAGE_FORMAT_RGB888;
    decode.out_scale = JPEG_IMAGE_SCALE_1_4;
    decode.advanced.working_buffer = decoder_work;
    decode.advanced.working_buffer_size = 65 * 1024;
    esp_jpeg_image_output_t output = {};
    esp_err_t result = esp_jpeg_decode(&decode, &output);

    if (result == ESP_OK && output.width == vision::kWidth && output.height == vision::kHeight) {
      for (int i = 0; i < vision::kPixels; ++i) {
        const uint8_t *pixel = rgb + i * 3;
        gray[i] = (77 * pixel[0] + 150 * pixel[1] + 29 * pixel[2]) >> 8;
      }
      const uint32_t now_ms = millis();
      xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
#ifdef HYBRID_TINYML
      const uint32_t first_new_event = g_vision->next_event_id();
#endif
      g_vision->process(gray, now_ms);
      ++processed;
      g_stats.processing_latency_ms = (micros() - processing_started_us) / 1000.0f;
      g_stats.last_frame_ms = now_ms;
#ifdef HYBRID_TINYML
      const bool verify_on = g_vision->config().verification_enabled && person_inference_stats().ready;
      const float roi_padding = g_vision->config().roi_padding;
      const uint32_t frame_id = g_vision->frame_id();
      struct JobSpec {
        bool is_crossing;
        uint32_t event_id;
        uint32_t track_id;
        vision::Blob box;
      };
      JobSpec crossing_jobs[vision::kMaxTracks];
      uint8_t crossing_count = 0;
      JobSpec precheck_job = {};
      bool has_precheck = false;

      if (verify_on && frame->len <= kJpegCapacity) {
        for (uint8_t i = 0; i < g_vision->event_count() && crossing_count < vision::kMaxTracks; ++i) {
          const auto &event = g_vision->events()[(g_vision->event_start() + i) % vision::kMaxEvents];
          if (event.id < first_new_event) continue;
          for (int j = 0; j < vision::kMaxTracks; ++j) {
            const auto &track = g_vision->tracks()[j];
            if (track.active && track.id == event.track_id) {
              crossing_jobs[crossing_count++] = {true, event.id, event.track_id, track.box};
              break;
            }
          }
        }
        // Motion/track-triggered pre-verification only when no crossing is pending and worker queue is idle.
        if (crossing_count == 0 && pending_jobs_queue &&
            uxQueueMessagesWaiting(pending_jobs_queue) == 0) {
          const uint32_t interval_ms = g_vision->config().inference_interval_ms;
          int best_priority = -1;
          for (int j = 0; j < vision::kMaxTracks; ++j) {
            const auto &track = g_vision->tracks()[j];
            if (!track.active || !track.matched) continue;
            if (track.last_enqueued_ms && static_cast<uint32_t>(now_ms - track.last_enqueued_ms) < interval_ms)
              continue;
            const bool approaching = track.state == vision::TrackState::Entering ||
                                     track.state == vision::TrackState::Exiting;
            const uint32_t age_ms = now_ms - track.first_seen_ms;
            if (!approaching && age_ms < 250) continue;
            if (!approaching && track.classification == vision::ClassificationState::PersonVerified &&
                static_cast<uint32_t>(now_ms - track.last_inference_ms) < g_vision->config().verification_validity_ms / 2)
              continue;
            int priority = approaching ? 200 : 100;
            if (track.classification == vision::ClassificationState::Unverified ||
                track.classification == vision::ClassificationState::Uncertain)
              priority += 50;
            if (priority > best_priority) {
              best_priority = priority;
              precheck_job = {false, 0, track.id, track.box};
              has_precheck = true;
            }
          }
        }
      }
      xSemaphoreGive(g_vision_mutex);

      for (uint8_t i = 0; i < crossing_count; ++i) {
        const auto &spec = crossing_jobs[i];
        uint8_t slot = 0;
        if (prepare_inference_slot(&slot, true, spec.event_id, spec.track_id, frame_id, now_ms,
                                   spec.box, roi_padding, frame->buf, frame->len)) {
          xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
          g_vision->mark_event_pending(spec.event_id, now_ms);
          g_vision->mark_track_enqueued(spec.track_id, now_ms);
          xSemaphoreGive(g_vision_mutex);
          if (submit_inference_slot(slot)) {
            xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
            g_stats.inference_queue_depth = static_cast<uint32_t>(uxQueueMessagesWaiting(pending_jobs_queue));
            xSemaphoreGive(g_vision_mutex);
          } else {
            xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
            ++g_stats.dropped_inference_jobs;
            g_vision->apply_verification(spec.event_id, vision::VerificationStatus::Uncertain, -1.0f);
            xSemaphoreGive(g_vision_mutex);
          }
        } else {
          xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
          ++g_stats.dropped_inference_jobs;
          g_vision->apply_verification(spec.event_id, vision::VerificationStatus::Uncertain, -1.0f);
          xSemaphoreGive(g_vision_mutex);
        }
      }
      if (has_precheck) {
        uint8_t slot = 0;
        if (prepare_inference_slot(&slot, false, 0, precheck_job.track_id, frame_id, now_ms,
                                   precheck_job.box, roi_padding, frame->buf, frame->len)) {
          xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
          g_vision->mark_track_enqueued(precheck_job.track_id, now_ms);
          xSemaphoreGive(g_vision_mutex);
          if (submit_inference_slot(slot)) {
            xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
            g_stats.inference_queue_depth = static_cast<uint32_t>(uxQueueMessagesWaiting(pending_jobs_queue));
            xSemaphoreGive(g_vision_mutex);
          }
        }
      }
#else
      xSemaphoreGive(g_vision_mutex);
#endif
    } else {
      xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
      ++g_stats.decode_failures;
      xSemaphoreGive(g_vision_mutex);
    }

    esp_camera_fb_return(frame);

    uint32_t elapsed = millis() - window_started;
    if (elapsed >= 1000) {
      xSemaphoreTake(g_vision_mutex, portMAX_DELAY);
      g_stats.capture_fps = captured * 1000.0f / elapsed;
      g_stats.processing_fps = processed * 1000.0f / elapsed;
#ifdef HYBRID_TINYML
      if (pending_jobs_queue)
        g_stats.inference_queue_depth = static_cast<uint32_t>(uxQueueMessagesWaiting(pending_jobs_queue));
#endif
      xSemaphoreGive(g_vision_mutex);
      captured = processed = 0;
      window_started = millis();
    }
    uint32_t frame_time = millis() - started_ms;
    if (frame_time < CAMERA_INTERVAL_MS)
      vTaskDelay(pdMS_TO_TICKS(CAMERA_INTERVAL_MS - frame_time));
  }
}

}  // namespace

bool start_camera_runtime() {
  if (!psramFound()) return false;
  frame_mutex = xSemaphoreCreateMutex();
  g_vision_mutex = xSemaphoreCreateMutex();
  latest_jpeg = static_cast<uint8_t *>(allocate_psram(kJpegCapacity));
  rgb = static_cast<uint8_t *>(allocate_psram(vision::kPixels * 3));
  gray = static_cast<uint8_t *>(allocate_psram(vision::kPixels));
  decoder_work = static_cast<uint8_t *>(allocate_psram(65 * 1024));
  void *core_storage = allocate_psram(sizeof(vision::Core));
  if (!frame_mutex || !g_vision_mutex || !latest_jpeg || !rgb || !gray ||
      !decoder_work || !core_storage) return false;
  g_vision = new (core_storage) vision::Core();
#ifdef HYBRID_TINYML
  if (init_person_verifier()) {
    free_slots_queue = xQueueCreate(kJobPoolSize, sizeof(uint8_t));
    pending_jobs_queue = xQueueCreate(kJobPoolSize, sizeof(uint8_t));
    if (free_slots_queue && pending_jobs_queue) {
      bool pool_ok = true;
      for (uint8_t i = 0; i < kJobPoolSize; ++i) {
        job_pool[i].jpeg = static_cast<uint8_t *>(allocate_psram(kJpegCapacity));
        if (!job_pool[i].jpeg) { pool_ok = false; break; }
        xQueueSend(free_slots_queue, &i, 0);
      }
      if (pool_ok) {
        // Core 0 priority 1: Wi-Fi (23), LWIP (18), httpd (5) preempt inference; Core 1 camera stays 10 FPS.
        xTaskCreatePinnedToCore(tinyml_worker, "tinyml_worker", 12288, nullptr, 1, nullptr, 0);
      }
    }
  }
#endif
  snprintf(g_boot_session_id, sizeof(g_boot_session_id), "%08lx%08lx",
           static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
  pinMode(kFlashLed, OUTPUT);
  digitalWrite(kFlashLed, LOW);
  // Camera + classical CV stays on Core 1 at priority 2 without being blocked by TinyML.
  return xTaskCreatePinnedToCore(camera_loop, "camera_vision", 8192, nullptr, 2, nullptr, 1) == pdPASS;
}

bool copy_latest_jpeg(uint8_t *destination, size_t capacity, size_t *length, uint32_t *frame_id) {
  if (!destination || !length || !frame_id || !frame_mutex) return false;
  xSemaphoreTake(frame_mutex, portMAX_DELAY);
  bool available = latest_length && latest_length <= capacity;
  if (available) {
    memcpy(destination, latest_jpeg, latest_length);
    *length = latest_length;
    *frame_id = camera_frame_id;
  }
  xSemaphoreGive(frame_mutex);
  return available;
}

uint32_t latest_camera_frame_id() {
  if (!frame_mutex) return 0;
  xSemaphoreTake(frame_mutex, portMAX_DELAY);
  uint32_t value = camera_frame_id;
  xSemaphoreGive(frame_mutex);
  return value;
}

void request_flash(uint32_t duration_ms) {
  flash_until_ms = millis() + duration_ms;
}
