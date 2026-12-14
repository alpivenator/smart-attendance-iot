#pragma once

#include <cstddef>
#include <cstdint>

#include "vision_core.h"

struct InferenceStats {
  bool ready = false;
  uint32_t count = 0;
  uint32_t failures = 0;
  uint32_t last_latency_ms = 0;
  uint32_t arena_used_bytes = 0;
  float last_person_score = -1.0f;
  float last_non_person_score = -1.0f;
  float input_scale = 0.0f;
  int32_t input_zero_point = 0;
  float output_scale = 0.0f;
  int32_t output_zero_point = 0;
};

bool init_person_verifier();
bool classify_roi_jpeg(uint8_t *jpeg, size_t length, const vision::Blob &box,
                       float padding, float *person_score, float *non_person_score);
InferenceStats person_inference_stats();
