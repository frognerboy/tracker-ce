// A clock that moves only when a test moves it.
#pragma once
#include "Platform.h"
#include <elapsedMillis.h>

struct FakeTimer : Timer
{
    uint32_t now = 5000;
    uint32_t millis() override { return now; }
    uint32_t micros() override { return now * 1000; }
    void delay(int) override {}
    uint32_t clockCycles() override { return 0; }
    uint32_t clockCyclesPerUs() override { return 1; }
} fakeTimer;
