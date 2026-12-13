#pragma once
// Just enough of the ESP32 Arduino core for elc_can.cpp's TWAI part on the host (test_elc_can_tx.cpp).
#include <stdint.h>
#define INPUT 0
#define INPUT_PULLUP 1
#define LOW 0
uint32_t millis();
inline void delay(uint32_t) {}
inline void pinMode(int, int) {}
inline int digitalRead(int) { return 1; }
inline uint32_t analogReadMilliVolts(int) { return 0; }
