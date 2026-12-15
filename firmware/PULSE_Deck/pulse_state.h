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

struct DeckState {
  bool usbConnected = true; // USB CDC link from ESP32 side
  bool agentSeen = false;
  bool agentOnline = false;
  uint32_t lastMessageMs = 0;
  uint32_t lastStatusMs = 0;
  uint32_t lastHeartbeatMs = 0;
  uint32_t rxMessages = 0;
  uint32_t rxErrors = 0;
  char lastAgentVersion[24] = {0};
  CodexView codex;
  OpenCodeView opencode;
};
