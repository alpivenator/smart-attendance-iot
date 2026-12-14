idf_component_register(
  SRCS "main.cpp" "person_verifier.cpp" "../../esp32_cam/device_runtime.cpp"
       "../../esp32_cam/device_api.cpp"
       "../../esp32_cam/vision_core.cpp"
  INCLUDE_DIRS "." "../../esp32_cam"
  EMBED_FILES "../../tinyml_benchmark/main/person_detect.tflite"
  REQUIRES arduino-esp32 esp-tflite-micro esp32-camera esp_jpeg json esp_http_server esp_timer esp_psram
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE HYBRID_TINYML=1)
