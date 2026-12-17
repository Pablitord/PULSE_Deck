// Exercise the actual LVGL pointer, UART parser and flush path without a board.
#include "pulse_ui.h"
#include "pulse_protocol.h"
#include "pulse_panel.h"
#include "pulse_touch.h"
#include "deck_icons.h"
#include <cassert>
#include <cstring>

uint32_t simMillis = 1000;
SimSerial Serial;
static DeckState state;
static PulseClock wall;
static PulseSerialProtocol protocol;
static uint16_t screen[240][320];
static int left, top, width, height;
static bool down;
static uint16_t px, py;

namespace Panel {
TFT_eSPI tft;
void begin() {}
}
void TFT_eSPI::setAddrWindow(int x, int y, int w, int h) {
  assert(x >= 0 && y >= 0 && x+w <= 320 && y+h <= 240);
  left = x; top = y; width = w; height = h;
}
void TFT_eSPI::pushColors(uint16_t* data, int count, bool swap) {
  assert(swap && count == width * height);
  for (int i = 0; i < height; i++)
    memcpy(&screen[top+i][left], data+i*width, 2*width);
}
namespace Touch {
void begin() {}
bool read(uint16_t& x, uint16_t& y) { x = px; y = py; return down; }
bool pressed() { return down; }
bool present() { return true; }
uint16_t mappedX() { return px; }
uint16_t mappedY() { return py; }
uint16_t rawX() { return 239-py; }
uint16_t rawY() { return px; }
uint32_t taps() { return PulseUi::inputPresses(); }
}

static void frame(int duration = 60) {
  for (int i=0; i < duration; i+=5) {
    simMillis += 5;
    protocol.poll(state, wall);
    if (PulseUi::needsUpdate() || i == 0) PulseUi::update(state, wall);
    PulseUi::tick();
  }
}
static void tap(int x, int y) {
  px=x; py=y; down=true; frame();
  down=false; frame();
}
static void save(const char* file) {
  FILE* f = fopen(file, "wb");
  assert(f);
  fprintf(f, "P6\n320 240\n255\n");
  for (auto& row: screen) for (uint16_t rgb : row) {
    fputc((rgb>>11)*255/31, f);
    fputc(((rgb>>5)&63)*255/63, f);
    fputc((rgb&31)*255/31, f);
  }
  fclose(f);
}
static void receive(const std::string& type, std::string payload) {
  for (auto i = payload.find('\n'); i != std::string::npos; i = payload.find('\n')) payload.erase(i, 1);
  Serial.input = "{\"v\":1,\"source\":\"agent\",\"ts\":\"2026-12-16T20:46:00-05:00\",\"type\":\""
               + type + "\",\"payload\":" + payload + "}\n";
  frame();
  assert(state.rxErrors == 0);
}
static void status() {
  receive("status", R"({
    "launcher":true,"version":"0.6.0","weekday":2,
    "codex":{"status":"online","stale":false,"data":{"plan":"plus","updated_at":"2026-12-16T20:46:00-05:00",
      "primary":{"used_percent":53,"window_minutes":300,"resets_at":"2026-12-17T01:45:05-05:00","reset_seconds":17940,"peaks":[null,32,0,78,100,61,53]},
      "secondary":{"used_percent":36,"window_minutes":10080,"resets_at":"2026-12-19T13:17:47-05:00","reset_seconds":232260,"peaks":[null,70,93,14,25,31,36]}}},
    "opencode":{"status":"online","stale":false,"data":{"status":"active","model":{"name":"GPT-6.3 Astra","provider":"OpenAI","variant":"high"},
      "session":{"title":"PULSE Deck / ESP32-S3"},"context":{"used_tokens":23000,"max_tokens":200000,"used_percent":11.5}}}
  })");
}
int main() {
  PulseUi::begin();
  frame();
  tap(85,35);
  assert(Serial.output.empty());
  frame(1900);
  status();
  assert(wall.hour == 20 && state.codex.primary.remainingPercent == 47);
  assert(state.codex.primary.peaks[0] == -1 && state.codex.primary.peaks[4] == 100);
  save("apps.ppm");
  px=291; py=30; down=true; frame();
  px=93; frame(); down=false; frame();
  assert(Serial.output.empty());
  save("more.ppm");
  tap(25,65);
  for (int i=0; i<kAppCount; ++i) {
    if (i==12) tap(25,65);
    tap(87 + 66*(i%4), 37 + 73*((i%12)/4));
    StaticJsonDocument<512> msg;
    auto err = deserializeJson(msg, Serial.output);
    assert(!err && msg["type"] == "launch" && msg["payload"]["app"] == deckApps[i].id);
    uint32_t request = msg["payload"]["request_id"];
    assert(request);
    Serial.output.clear();
    receive("launch_result", "{\"request_id\":" + std::to_string(request) + ",\"result\":\"accepted\"}");
    frame(500);
    if (i%8==7) status();
  }
  tap(24,112); save("codex.ppm");
  auto oldPixel = screen[35+42][52+9+9+2];
  tap(95,76); save("history.ppm");
  assert(screen[35+42][52+9+9+2] != oldPixel);
  tap(73,20); tap(95,170); save("weekly.ppm");
  tap(73,20);
  receive("status", R"({"codex":{"stale":false,"data":{"primary":{"used_percent":99},"secondary":{"used_percent":0}}}})");
  save("low.ppm");
  status();
  tap(24,161);
  receive("status", R"({"activity":{"opencode":{"state":"approval","elapsed":56},"codex":{"state":"working","elapsed":187}}})");
  save("activity.ppm");
  tap(165,210); save("context.ppm");
  tap(24,210); save("status.ppm");
  tap(175,205); save("desktop.ppm");
  auto deskPixel = screen[68][25];
  tap(25,65); tap(25,65);
  assert(screen[68][25] != deskPixel);
  simMillis += PULSE_DESK_IDLE_MS;
  status(); frame();
  assert(screen[68][25] == deskPixel);
  auto bg = screen[13][17];
  receive("status", R"({"launcher":true,"activity":{"opencode":{"state":"done","event":1,"elapsed":86}}})");
  save("notice.ppm");
  assert(screen[13][17] != bg);
  tap(85,35);
  assert(screen[13][17] == bg && screen[68][25] == deskPixel && Serial.output.empty());
  receive("status", R"({"launcher":true,"activity":{"opencode":{"state":"done","event":1}}})");
  assert(screen[13][17] == bg);
  tap(85,35);
  assert(Serial.output.empty() && screen[68][25] != deskPixel);
  receive("status", R"({"launcher":true,"activity":{"opencode":{"state":"input","event":2}}})");
  save("question.ppm");
  tap(85,35);
  assert(Serial.output.empty());
  receive("status", R"({"launcher":true,"activity":{"codex":{"state":"failed","event":3}}})");
  save("error.ppm");
  frame(8200);
  tap(85,35);
  assert(Serial.output.find("\"app\":\"teams\"") != std::string::npos);
  Serial.output.clear();
  receive("touch_diagnostic", "{\"enabled\":true}");
  assert(PulseUi::touchDiagnostic());
  Serial.output.clear();
  receive("status", R"({"launcher":true,"activity":{"codex":{"state":"working","event":4}}})");
  tap(160,120); assert(Serial.output.empty());
  receive("touch_diagnostic", "{\"enabled\":false}");
  Serial.output.clear();
  tap(24,112);
  simMillis += 16000; frame(); save("offline.ppm");
  assert(!state.agentOnline);
  tap(25,65); tap(85,35);
  assert(Serial.output.empty());
  puts("LVGL: 24 launches, swipe, navigation, diagnostic isolation and offline checks passed.");
}
