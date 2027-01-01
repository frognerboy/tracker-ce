// What the driver of the keys needs of the real one
#pragma once
#include <cstdint>
enum { LOW, HIGH, INPUT_PULLUP, FALLING };
uint32_t millis();
uint32_t micros();
int digitalRead(int);
inline void pinMode(int, int) {}
inline void attachInterrupt(int, void (*)(), int) {}
inline void detachInterrupt(int) {}
