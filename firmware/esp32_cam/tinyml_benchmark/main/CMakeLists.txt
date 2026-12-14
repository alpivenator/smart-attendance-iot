set(embedded_files "person_detect.tflite")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/local_test_inputs.bin")
    list(APPEND embedded_files "local_test_inputs.bin")
endif()

idf_component_register(SRCS "main.cpp" EMBED_FILES ${embedded_files} REQUIRES esp_timer heap esp_partition)

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/local_test_inputs.bin")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE HAVE_LOCAL_TEST_INPUTS=1)
endif()
