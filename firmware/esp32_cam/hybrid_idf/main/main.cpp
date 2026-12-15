#include <Arduino.h>

#include "../../esp32_cam/esp32_cam.ino"

extern "C" void app_main() {
  initArduino();
  setup();
  for (;;) loop();
}
