#pragma once
#include <Arduino.h>

struct PulseClock {
  bool valid = false;
  int16_t year = 0;
  int8_t month = 0;
  int8_t day = 0;
  int8_t hour = 0;
  int8_t minute = 0;
  int8_t second = 0;
  uint32_t syncedMillis = 0;
};

struct CodexLimitView {
  bool present = false;
  float usedPercent = 0.0f;
  float remainingPercent = 0.0f;
  int windowMinutes = 0;
  int32_t resetSeconds = -1;
  int8_t peaks[7] = {-1,-1,-1,-1,-1,-1,-1};
  char resetsAt[40] = {0};
};

struct CodexView {
  bool hasData = false;
  bool stale = true;
  char status[16] = "unknown";
  char plan[24] = {0};
  char error[96] = {0};
  char updatedAt[40] = {0};
  CodexLimitView primary;
  CodexLimitView secondary;
};

struct OpenCodeContextView {
  bool present = false;
  int32_t usedTokens = -1;
  int32_t maxTokens = -1;
  float usedPercent = -1.0f;
  float remainingPercent = -1.0f;
  bool estimated = true;
};

struct OpenCodeModelView {
  char id[64] = {0};
  char name[64] = {0};
  char provider[40] = {0};
  char variant[32] = {0};
};

struct OpenCodeView {
  bool hasData = false;
  bool stale = true;
  char status[16] = "unknown"; // active/idle/offline/error
  char sessionTitle[96] = {0};
  char error[96] = {0};
  char updatedAt[40] = {0};
  OpenCodeModelView model;
  OpenCodeContextView context;
  bool quotaAvailable = false; // expected false
};

enum class TaskPhase : uint8_t { Unknown, Idle, Working, Approval, Input, Done, Failed, Interrupted };
struct TaskView {
  TaskPhase phase = TaskPhase::Unknown;
  uint32_t elapsed = 0;
  uint32_t event = 0;
};

struct DisplaySettings {
  uint8_t profile = 0, brightness = 100, accent = 0, idle = 3, banner = 8;
  bool light = false, symbols = true, motion = true, home = true, alerts = true;
};

struct DeckState {
  DisplaySettings settings;
  bool hasSettings = false;
  TaskView tasks[2]; // OpenCode, Codex
  bool usbConnected = true; // USB CDC link from ESP32 side
  bool agentSeen = false;
  bool agentOnline = false;
  bool launcher = false;
  int8_t weekday = -1; // Monday = 0, laptop local time
  uint32_t lastMessageMs = 0;
  uint32_t lastStatusMs = 0;
  uint32_t lastHeartbeatMs = 0;
  uint32_t rxMessages = 0;
  uint32_t rxErrors = 0;
  char lastAgentVersion[24] = {0};
  CodexView codex;
  OpenCodeView opencode;
};
