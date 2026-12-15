#include "person_verifier.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <jpeg_decoder.h>
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"

namespace {

constexpr size_t kArenaBytes = 192 * 1024;
constexpr int kModelWidth = 96;
constexpr int kModelHeight = 96;
constexpr int kCameraWidth = 320;
constexpr int kCameraHeight = 240;
constexpr size_t kRgbBytes = kCameraWidth * kCameraHeight * 3;
constexpr float kMinCropSide = 120.0f;

extern "C" const uint8_t model_start[] asm("_binary_person_detect_tflite_start");

uint8_t *arena = nullptr;
uint8_t *rgb = nullptr;
uint8_t *decoder_work = nullptr;
tflite::MicroInterpreter *interpreter = nullptr;
TfLiteTensor *input = nullptr;
TfLiteTensor *output = nullptr;
InferenceStats stats;
portMUX_TYPE stats_lock = portMUX_INITIALIZER_UNLOCKED;

void record_failure() {
  portENTER_CRITICAL(&stats_lock);
  ++stats.failures;
  portEXIT_CRITICAL(&stats_lock);
}

void *psram_alloc(size_t bytes) {
  return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

int clamp_int(int value, int low, int high) {
  return std::max(low, std::min(value, high));
}

float rgb_pixel_gray(const uint8_t *image, int x, int y) {
  const uint8_t *p = image + (y * kCameraWidth + x) * 3;
  return static_cast<float>((77 * p[0] + 150 * p[1] + 29 * p[2]) >> 8);
}

}  // namespace

bool init_person_verifier() {
  const auto *model = tflite::GetModel(model_start);
  if (model->version() != TFLITE_SCHEMA_VERSION) return false;
  arena = static_cast<uint8_t *>(psram_alloc(kArenaBytes));
  rgb = static_cast<uint8_t *>(psram_alloc(kRgbBytes));
  decoder_work = static_cast<uint8_t *>(psram_alloc(65 * 1024));
  if (!arena || !rgb || !decoder_work) return false;

  static tflite::MicroMutableOpResolver<5> ops;
  ops.AddAveragePool2D();
  ops.AddConv2D();
  ops.AddDepthwiseConv2D();
  ops.AddReshape();
  ops.AddSoftmax();
  alignas(tflite::MicroInterpreter) static uint8_t interpreter_storage[sizeof(tflite::MicroInterpreter)];
  interpreter = new (interpreter_storage) tflite::MicroInterpreter(model, ops, arena, kArenaBytes);
  if (interpreter->AllocateTensors() != kTfLiteOk) return false;
  input = interpreter->input(0);
  output = interpreter->output(0);
  if (input->type != kTfLiteInt8 || input->dims->size != 4 ||
      input->dims->data[0] != 1 || input->dims->data[1] != kModelHeight ||
      input->dims->data[2] != kModelWidth || input->dims->data[3] != 1 ||
      output->type != kTfLiteInt8 || output->dims->size != 2 ||
      output->dims->data[1] != 2 || input->params.scale <= 0 || output->params.scale <= 0)
    return false;
  portENTER_CRITICAL(&stats_lock);
  stats.ready = true;
  stats.arena_used_bytes = interpreter->arena_used_bytes();
  stats.input_scale = input->params.scale;
  stats.input_zero_point = input->params.zero_point;
  stats.output_scale = output->params.scale;
  stats.output_zero_point = output->params.zero_point;
  portEXIT_CRITICAL(&stats_lock);
  return true;
}

bool classify_roi_jpeg(uint8_t *jpeg, size_t length, const vision::Blob &box,
                       float padding, float *person_score, float *non_person_score) {
  if (person_score) *person_score = -1.0f;
  if (non_person_score) *non_person_score = -1.0f;
  if (!stats.ready || !jpeg || !length || !person_score || !non_person_score) {
    record_failure();
    return false;
  }

  esp_jpeg_image_cfg_t decode = {};
  decode.indata = jpeg;
  decode.indata_size = length;
  decode.outbuf = rgb;
  decode.outbuf_size = kRgbBytes;
  decode.out_format = JPEG_IMAGE_FORMAT_RGB888;
  decode.out_scale = JPEG_IMAGE_SCALE_0;
  decode.advanced.working_buffer = decoder_work;
  decode.advanced.working_buffer_size = 65 * 1024;
  esp_jpeg_image_output_t decoded = {};
  if (esp_jpeg_decode(&decode, &decoded) != ESP_OK ||
      decoded.width != kCameraWidth || decoded.height != kCameraHeight) {
    record_failure();
    return false;
  }

  const float effective_padding = std::max(1.0f, std::min(padding, 2.5f));
  const float center_x = (box.cx + 0.5f) * 4.0f;
  const float center_y = (box.cy + 0.5f) * 4.0f;
  const float padded_side = std::max(box.width, box.height) * 4.0f * effective_padding;
  const float side = std::max(kMinCropSide, std::min(padded_side, static_cast<float>(kCameraHeight)));
  const float max_x0 = static_cast<float>(kCameraWidth) - side;
  const float max_y0 = static_cast<float>(kCameraHeight) - side;
  const float crop_x0 = std::max(0.0f, std::min(center_x - side * 0.5f, max_x0));
  const float crop_y0 = std::max(0.0f, std::min(center_y - side * 0.5f, max_y0));

  const float inv_scale = 1.0f / input->params.scale;
  const int zero_point = input->params.zero_point;
  const float step_y = side / static_cast<float>(kModelHeight);
  const float step_x = side / static_cast<float>(kModelWidth);

  for (int y = 0; y < kModelHeight; ++y) {
    const float fy = crop_y0 + (static_cast<float>(y) + 0.5f) * step_y - 0.5f;
    const int y0 = clamp_int(static_cast<int>(std::floor(fy)), 0, kCameraHeight - 1);
    const int y1 = std::min(y0 + 1, kCameraHeight - 1);
    const float wy = std::max(0.0f, std::min(1.0f, fy - static_cast<float>(y0)));
    for (int x = 0; x < kModelWidth; ++x) {
      const float fx = crop_x0 + (static_cast<float>(x) + 0.5f) * step_x - 0.5f;
      const int x0 = clamp_int(static_cast<int>(std::floor(fx)), 0, kCameraWidth - 1);
      const int x1 = std::min(x0 + 1, kCameraWidth - 1);
      const float wx = std::max(0.0f, std::min(1.0f, fx - static_cast<float>(x0)));

      const float g00 = rgb_pixel_gray(rgb, x0, y0);
      const float g10 = rgb_pixel_gray(rgb, x1, y0);
      const float g01 = rgb_pixel_gray(rgb, x0, y1);
      const float g11 = rgb_pixel_gray(rgb, x1, y1);
      const float top = g00 + (g10 - g00) * wx;
      const float bottom = g01 + (g11 - g01) * wx;
      const float gray = top + (bottom - top) * wy;

      // Normalize 8-bit grayscale [0, 255] to [-1.0, +1.0] before applying tensor quantization.
      const float normalized = (gray - 127.5f) / 127.5f;
      const int quantized = static_cast<int>(std::lround(normalized * inv_scale)) + zero_point;
      input->data.int8[y * kModelWidth + x] = static_cast<int8_t>(clamp_int(quantized, -128, 127));
    }
  }

  const int64_t started = esp_timer_get_time();
  const TfLiteStatus result = interpreter->Invoke();
  const uint32_t elapsed_ms = static_cast<uint32_t>((esp_timer_get_time() - started) / 1000);
  portENTER_CRITICAL(&stats_lock);
  stats.last_latency_ms = elapsed_ms;
  ++stats.count;
  portEXIT_CRITICAL(&stats_lock);
  if (result != kTfLiteOk) {
    record_failure();
    return false;
  }

  const float np = (output->data.int8[0] - output->params.zero_point) * output->params.scale;
  const float p = (output->data.int8[1] - output->params.zero_point) * output->params.scale;
  *non_person_score = np;
  *person_score = p;
  portENTER_CRITICAL(&stats_lock);
  stats.last_non_person_score = np;
  stats.last_person_score = p;
  portEXIT_CRITICAL(&stats_lock);
  return true;
}

InferenceStats person_inference_stats() {
  portENTER_CRITICAL(&stats_lock);
  InferenceStats snapshot = stats;
  portEXIT_CRITICAL(&stats_lock);
  return snapshot;
}
