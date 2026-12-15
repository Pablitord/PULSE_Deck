#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include "pulse_state.h"
#include "pulse_config.h"

namespace PulseUi {
void begin();
void tick();
void setBrightness(uint8_t percent);
uint8_t brightness();
void setSleepOption(uint8_t index);
uint8_t sleepOptionIndex();
uint32_t sleepTimeoutMs();
void onUserActivity();
bool isSleeping();
void wake();
void sleep();
void markDirty(); // force refresh on next update
void setTouchDiagnostic(bool enabled);
bool touchDiagnostic();
uint32_t inputReads();
uint32_t inputPresses();
uint32_t inputReleases();
uint32_t buttonEvents();
void update(const DeckState& state, const PulseClock& clock, bool force = false);
}  // namespace PulseUi
