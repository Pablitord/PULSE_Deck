#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include "pulse_state.h"
#include "pulse_config.h"

namespace PulseUi {
void begin();
void tick();
void markDirty(); // force refresh on next update
bool needsUpdate();
void launchResult(uint32_t request, const char* result);
void setTouchDiagnostic(bool enabled);
bool touchDiagnostic();
uint32_t inputReads();
uint32_t inputPresses();
uint32_t inputReleases();
uint32_t buttonEvents();
void update(const DeckState& state, const PulseClock& clock, bool force = false);
}  // namespace PulseUi
