#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "vision_core.h"

constexpr size_t kJpegCapacity = 96 * 1024;

struct RuntimeStats {
  float capture_fps = 0;
  float processing_fps = 0;
  float processing_latency_ms = 0;
  uint32_t capture_failures = 0;
  uint32_t decode_failures = 0;
  uint32_t oversized_frames = 0;
  uint32_t last_frame_ms = 0;
  uint32_t inference_queue_depth = 0;
  uint32_t dropped_inference_jobs = 0;
};

extern vision::Core *g_vision;
extern SemaphoreHandle_t g_vision_mutex;
extern RuntimeStats g_stats;
extern char g_boot_session_id[17];

bool start_camera_runtime();
bool copy_latest_jpeg(uint8_t *destination, size_t capacity, size_t *length, uint32_t *frame_id);
uint32_t latest_camera_frame_id();
void request_flash(uint32_t duration_ms);
