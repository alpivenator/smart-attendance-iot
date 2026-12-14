#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"

namespace {

constexpr char kTag[] = "person_benchmark";
constexpr size_t kArenaBytes = 192 * 1024;
constexpr int kRuns = 5;
constexpr int kSampleCount = 12;
constexpr int kInputPixels = 96 * 96;

struct BenchmarkReport {
  uint32_t magic = 0x314d4c54;
  uint32_t version = 1;
  uint32_t stage = 0;
  uint32_t model_bytes = 0;
  uint32_t arena_capacity = kArenaBytes;
  uint32_t arena_used = 0;
  uint32_t heap_before = 0;
  uint32_t heap_after = 0;
  uint32_t psram_before = 0;
  uint32_t psram_after = 0;
  uint32_t run_count = 0;
  uint32_t latency_us[kRuns] = {};
  uint32_t status[kRuns] = {};
  int32_t output_no_person = 0;
  int32_t output_person = 0;
  uint32_t complete = 0x454e4f44;
};
static_assert(sizeof(BenchmarkReport) == 96);

struct SampleReport {
  uint32_t magic = 0x31504d53;
  uint32_t version = 1;
  uint32_t count = 0;
  uint32_t pixels_per_sample = kInputPixels;
  uint8_t labels[kSampleCount] = {};
  int8_t output[kSampleCount][2] = {};
  uint32_t latency_us[kSampleCount] = {};
  uint8_t status[kSampleCount] = {};
  uint32_t complete = 0x454e4f44;
};
static_assert(sizeof(SampleReport) == 116);

void save_report(const BenchmarkReport &report, const SampleReport *samples = nullptr) {
  const auto *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
      static_cast<esp_partition_subtype_t>(0x40), "metrics");
  if (!partition || esp_partition_erase_range(partition, 0, 4096) != ESP_OK ||
      esp_partition_write(partition, 0, &report, sizeof(report)) != ESP_OK ||
      (samples && esp_partition_write(partition, 128, samples, sizeof(*samples)) != ESP_OK))
    ESP_LOGE(kTag, "Metrics partition write failed");
}

extern "C" const uint8_t model_start[] asm("_binary_person_detect_tflite_start");
extern "C" const uint8_t model_end[] asm("_binary_person_detect_tflite_end");
#ifdef HAVE_LOCAL_TEST_INPUTS
extern "C" const uint8_t samples_start[] asm("_binary_local_test_inputs_bin_start");
extern "C" const uint8_t samples_end[] asm("_binary_local_test_inputs_bin_end");
#endif

void run_benchmark(void *) {
  BenchmarkReport report;
  const size_t model_bytes = model_end - model_start;
  report.model_bytes = model_bytes;
  const auto *model = tflite::GetModel(model_start);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    ESP_LOGE(kTag, "Model schema mismatch: %d vs %d", model->version(), TFLITE_SCHEMA_VERSION);
    save_report(report);
    vTaskDelete(nullptr);
    return;
  }

  const size_t heap_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const size_t psram_before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  report.heap_before = heap_before;
  report.psram_before = psram_before;
  report.stage = 1;
  auto *arena = static_cast<uint8_t *>(heap_caps_malloc(kArenaBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!arena) {
    ESP_LOGE(kTag, "PSRAM arena allocation failed: %u bytes", static_cast<unsigned>(kArenaBytes));
    save_report(report);
    vTaskDelete(nullptr);
    return;
  }

  tflite::MicroMutableOpResolver<5> ops;
  ops.AddAveragePool2D();
  ops.AddConv2D();
  ops.AddDepthwiseConv2D();
  ops.AddReshape();
  ops.AddSoftmax();
  tflite::MicroInterpreter interpreter(model, ops, arena, kArenaBytes);
  if (interpreter.AllocateTensors() != kTfLiteOk) {
    ESP_LOGE(kTag, "AllocateTensors failed");
    report.stage = 2;
    save_report(report);
    free(arena);
    vTaskDelete(nullptr);
    return;
  }

  TfLiteTensor *input = interpreter.input(0);
  TfLiteTensor *output = interpreter.output(0);
  if (input->type != kTfLiteInt8 || input->dims->size != 4 || input->dims->data[0] != 1 ||
      input->dims->data[1] != 96 || input->dims->data[2] != 96 || input->dims->data[3] != 1 ||
      output->type != kTfLiteInt8 || output->dims->size != 2 || output->dims->data[1] != 2) {
    ESP_LOGE(kTag, "Unexpected input or output tensor");
    report.stage = 3;
    save_report(report);
    free(arena);
    vTaskDelete(nullptr);
    return;
  }

  // Mid-gray synthetic input measures inference cost, not detection quality.
  const int8_t mid_gray = 0;
  std::memset(input->data.int8, mid_gray, 96 * 96);
  report.stage = 4;
  report.arena_used = interpreter.arena_used_bytes();
  report.heap_after = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  report.psram_after = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  ESP_LOGI(kTag, "model_bytes=%u arena_capacity=%u arena_used=%u input_scale=%.8f input_zero=%d output_scale=%.8f output_zero=%d",
           static_cast<unsigned>(model_bytes), static_cast<unsigned>(kArenaBytes),
           static_cast<unsigned>(interpreter.arena_used_bytes()), input->params.scale,
           input->params.zero_point, output->params.scale, output->params.zero_point);
  ESP_LOGI(kTag, "heap_before=%u heap_after_init=%u psram_before=%u psram_after_init=%u",
           static_cast<unsigned>(heap_before),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
           static_cast<unsigned>(psram_before),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));

  for (int run = 0; run < kRuns; ++run) {
    const int64_t started = esp_timer_get_time();
    TfLiteStatus result = interpreter.Invoke();
    const int64_t elapsed_us = esp_timer_get_time() - started;
    ESP_LOGI(kTag, "run=%d status=%d latency_us=%lld free_heap=%u free_psram=%u output_int8=[%d,%d]",
             run + 1, result, static_cast<long long>(elapsed_us),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)),
             output->data.int8[0], output->data.int8[1]);
    report.latency_us[run] = elapsed_us;
    report.status[run] = result;
    report.run_count = run + 1;
    report.output_no_person = output->data.int8[0];
    report.output_person = output->data.int8[1];
    if (result != kTfLiteOk) break;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  report.stage = 5;
#ifdef HAVE_LOCAL_TEST_INPUTS
  SampleReport samples;
  constexpr uint8_t labels[kSampleCount] = {0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2};
  if (samples_end - samples_start == kSampleCount * kInputPixels) {
    for (int index = 0; index < kSampleCount; ++index) {
      samples.labels[index] = labels[index];
      std::memcpy(input->data.int8, samples_start + index * kInputPixels, kInputPixels);
      const int64_t started = esp_timer_get_time();
      const TfLiteStatus result = interpreter.Invoke();
      samples.latency_us[index] = esp_timer_get_time() - started;
      samples.status[index] = result;
      samples.output[index][0] = output->data.int8[0];
      samples.output[index][1] = output->data.int8[1];
      samples.count = index + 1;
      if (result != kTfLiteOk) break;
      vTaskDelay(pdMS_TO_TICKS(10));
    }
    ESP_LOGI(kTag, "Completed %u local image samples", static_cast<unsigned>(samples.count));
  } else {
    ESP_LOGE(kTag, "Unexpected sample data size: %u", static_cast<unsigned>(samples_end - samples_start));
  }
  save_report(report, &samples);
#else
  save_report(report);
#endif
  free(arena);
  vTaskDelete(nullptr);
}

}  // namespace

extern "C" void app_main() {
  if (xTaskCreate(run_benchmark, "person_benchmark", 16 * 1024, nullptr, 3, nullptr) != pdPASS)
    ESP_LOGE(kTag, "Benchmark task creation failed");
}
