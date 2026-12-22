#include "pulse_protocol.h"
#include "pulse_ui.h"
#include <string.h>

namespace {
static bool isObject(JsonVariantConst v) { return v.is<JsonObjectConst>(); }

static float clampPercent(float v) {
  if (isnan(v) || isinf(v)) return 0.0f;
  if (v < 0.0f) return 0.0f;
  if (v > 100.0f) return 100.0f;
  return v;
}
}  // namespace

void PulseSerialProtocol::begin() {
  Serial.setRxBufferSize(4096);
  Serial.begin(115200);
  resetLine();
}

void PulseSerialProtocol::resetLine() {
  len_ = 0;
  overflow_ = false;
  buf_[0] = '\0';
}

bool PulseSerialProtocol::consumeStatusUpdated() {
  const bool v = statusUpdated_;
  statusUpdated_ = false;
  return v;
}

bool PulseSerialProtocol::consumeClockUpdated() {
  const bool v = clockUpdated_;
  clockUpdated_ = false;
  return v;
}

void PulseSerialProtocol::poll(DeckState& state, PulseClock& clock) {
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c < 0) break;
    if (c == '\r') continue;
    if (c == '\n') {
      if (!overflow_ && len_ > 0) {
        buf_[len_] = '\0';
        handleLine(buf_, len_, state, clock);
      } else if (overflow_) {
        state.rxErrors++;
      }
      resetLine();
      continue;
    }
    if (overflow_) continue;
    if (len_ < kBufSize) {
      buf_[len_++] = static_cast<char>(c);
    } else {
      overflow_ = true; // drop until newline
    }
  }

  // Mark disconnected if we haven't heard from agent in a while.
  const uint32_t now = millis();
  if (state.agentSeen && (now - state.lastMessageMs > PULSE_STALE_DATA_MS)) {
    state.agentOnline = false;
  }
}

void PulseSerialProtocol::copyStr(char* dst, size_t dstSize, JsonVariantConst src) {
  if (!dst || dstSize == 0) return;
  const char* s = src.as<const char*>();
  if (!s) {
    if (dst[0] != '\0') dst[0] = '\0';
    return;
  }
  strncpy(dst, s, dstSize - 1);
  dst[dstSize - 1] = '\0';
}

void PulseSerialProtocol::sendLaunch(const char* app, uint32_t request) {
  // app comes from the compiled catalog, not a user-entered path.
  Serial.printf("{\"v\":1,\"type\":\"launch\",\"source\":\"device\","
                "\"payload\":{\"app\":\"%s\",\"request_id\":%lu}}\n",
                app, static_cast<unsigned long>(request));
}

void PulseSerialProtocol::parseLocalTime(const char* iso, PulseClock& clock) {
  // Both ts and resets_at already contain the laptop's local wall time.
  if (!iso || strlen(iso) < 19) return;
  int y=0,mo=0,d=0,h=0,mi=0,s=0;
  if (sscanf(iso, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return;
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 ||
      mi < 0 || mi > 59 || s < 0 || s > 59) return;
  clock.year = y;
  clock.month = mo;
  clock.day = d;
  clock.hour = h;
  clock.minute = mi;
  clock.second = s;
  clock.valid = true;
  clock.syncedMillis = millis();
}

void PulseSerialProtocol::handleLine(const char* line, size_t n, DeckState& state, PulseClock& clock) {
  if (n == 0 || n > PULSE_SERIAL_MAX_LINE) {
    state.rxErrors++;
    return;
  }
  // Filter to JSON object lines only.
  const char* p = line;
  while (*p == ' ' || *p == '\t') p++;
  if (*p != '{') return; // ignore boot logs / garbage

  StaticJsonDocument<256> filter;
  filter["v"] = true;
  filter["type"] = true;
  filter["ts"] = true;
  filter["payload"] = true;

  // Use a generous document for status payloads.
  DynamicJsonDocument doc(PULSE_JSON_DOC_CAPACITY);
  DeserializationError err = deserializeJson(doc, p, n - (p - line), DeserializationOption::Filter(filter));
  if (err) {
    // Try smaller/no-filter parse for simple messages.
    doc.clear();
    err = deserializeJson(doc, p, n - (p - line));
    if (err) {
      state.rxErrors++;
      return;
    }
  }
  if (!doc.is<JsonObject>()) {
    state.rxErrors++;
    return;
  }
  handleJson(doc, state, clock);
}

static void parseLimit(JsonVariantConst src, CodexLimitView& out) {
  out = CodexLimitView();
  for (int i = 0; i < 7; ++i) {
    int peak = src["peaks"][i] | -1;
    if (peak >= 0 && peak <= 100) out.peaks[i] = peak;
  }
  if (!isObject(src)) { out.present = false; return; }
  if (!src["remaining_percent"].is<float>() && !src["used_percent"].is<float>()) { out.present = false; return; }
  out.present = true;
  out.usedPercent = clampPercent(src["used_percent"].is<float>() ? src["used_percent"].as<float>()
                                                                : 100.f - src["remaining_percent"].as<float>());
  out.remainingPercent = 100.f - out.usedPercent;
  out.windowMinutes = src["window_minutes"] | 0;
  out.resetSeconds = src["reset_seconds"] | -1;
  const char* r = src["resets_at"].as<const char*>();
  if (r) { strncpy(out.resetsAt, r, sizeof(out.resetsAt)-1); out.resetsAt[sizeof(out.resetsAt)-1]='\0'; }
  else out.resetsAt[0] = '\0';
}

void PulseSerialProtocol::handleJson(JsonDocument& doc, DeckState& state, PulseClock& clock) {
  const int v = doc["v"] | 0;
  const char* type = doc["type"] | "";
  if (v != PULSE_PROTOCOL_VERSION || !type[0] || !doc["payload"].is<JsonObject>()) {
    state.rxErrors++;
    return;
  }
  state.rxMessages++;
  state.lastMessageMs = millis();
  state.agentSeen = true;
  state.agentOnline = true;

  const char* ts = doc["ts"].as<const char*>();
  if (ts) parseLocalTime(ts, clock), clockUpdated_ = true;

  JsonVariantConst payload = doc["payload"];
  if (strcmp(type, "status") == 0) {
    handleStatus(payload, state, clock);
  } else if (strcmp(type, "launch_result") == 0) {
    PulseUi::launchResult(payload["request_id"] | 0UL, payload["result"] | "failed");
  } else if (strcmp(type, "hello_ack") == 0) {
    copyStr(state.lastAgentVersion, sizeof(state.lastAgentVersion), payload["version"]);
  } else if (strcmp(type, "heartbeat") == 0) {
    state.lastHeartbeatMs = millis();
  } else if (strcmp(type, "touch_diagnostic") == 0 &&
             payload.is<JsonObjectConst>() && payload["enabled"].is<bool>()) {
    PulseUi::setTouchDiagnostic(payload["enabled"].as<bool>());
    Serial.printf("{\"v\":1,\"type\":\"touch_diagnostic_ack\",\"source\":\"device\",\"payload\":{\"enabled\":%s}}\n",
                  PulseUi::touchDiagnostic() ? "true" : "false");
  } else if (strcmp(type, "ping") == 0 && payload.is<JsonObjectConst>()) {
    StaticJsonDocument<256> reply;
    reply["v"] = PULSE_PROTOCOL_VERSION;
    reply["type"] = "pong";
    reply["source"] = "device";
    reply["payload"]["nonce"] = payload["nonce"];
    serializeJson(reply, Serial);
    Serial.println();
  } else if (strcmp(type, "pong") == 0) {
    // keepalive response; nothing else
  } else {
    // Unknown but valid envelope: ignore (forward compatible).
  }
}

static TaskView parseTask(JsonVariantConst data) {
  TaskView task;
  const char* value = data["state"] | "";
  const char* names[] = {"unknown","idle","working","approval","input","done","failed","interrupted"};
  for (unsigned i=0; i<sizeof(names)/sizeof(names[0]); ++i) {
    if (strcmp(value, names[i]) == 0) task.phase = static_cast<TaskPhase>(i);
  }
  task.elapsed = data["elapsed"] | 0U;
  task.event = data["event"] | 0U;
  return task;
}

static void parseSettings(JsonVariantConst src, DeckState& state) {
  if (!isObject(src)) return;
  DisplaySettings s = state.settings;
  int profile = src["profile"] | -1;
  int brightness = src["brightness"] | -1;
  int accent = src["accent"] | -1;
  int idle = src["idle"] | -1;
  int banner = src["banner"] | -1;
  if (profile < 0 || profile > 2 || brightness < 10 || brightness > 100 || brightness % 10 ||
      accent < 0 || accent > 3 || idle < 0 || idle > 30 || banner < 3 || banner > 15 ||
      !src["light"].is<bool>() || !src["symbols"].is<bool>() || !src["motion"].is<bool>() ||
      !src["home"].is<bool>() || !src["alerts"].is<bool>()) return;
  s.profile = profile;
  s.brightness = brightness;
  s.accent = accent;
  s.idle = idle;
  s.banner = banner;
  s.light = src["light"];
  s.symbols = src["symbols"];
  s.motion = src["motion"];
  s.home = src["home"];
  s.alerts = src["alerts"];
  state.settings = s;
  state.hasSettings = true;
}

void PulseSerialProtocol::handleStatus(JsonVariantConst payload, DeckState& state, PulseClock& clock) {
  if (!isObject(payload)) { state.rxErrors++; return; }

  const char* agentVersion = payload["version"].as<const char*>();
  state.launcher = payload["launcher"] | false;
  parseSettings(payload["settings"], state);
  state.tasks[0] = parseTask(payload["activity"]["opencode"]);
  state.tasks[1] = parseTask(payload["activity"]["codex"]);
  int weekday = payload["weekday"] | -1;
  state.weekday = weekday >= 0 && weekday < 7 ? weekday : -1;
  if (agentVersion) copyStr(state.lastAgentVersion, sizeof(state.lastAgentVersion), payload["version"]);

  // Codex
  JsonVariantConst codex = payload["codex"];
  if (isObject(codex)) {
    CodexView& c = state.codex;
    const char* st = codex["status"] | "unknown";
    strncpy(c.status, st, sizeof(c.status)-1); c.status[sizeof(c.status)-1]='\0';
    c.stale = codex["stale"] | true;
    c.hasData = isObject(codex["data"]) || c.hasData;
    copyStr(c.error, sizeof(c.error), codex["error"]);
    copyStr(c.updatedAt, sizeof(c.updatedAt), codex["updated_at"]);
    JsonVariantConst data = codex["data"];
    if (isObject(data)) {
      c.hasData = true;
      copyStr(c.plan, sizeof(c.plan), data["plan"]);
      parseLimit(data["primary"], c.primary);
      parseLimit(data["secondary"], c.secondary);
      const char* upd = data["updated_at"].as<const char*>();
      if (upd) copyStr(c.updatedAt, sizeof(c.updatedAt), data["updated_at"]);
    } else c.stale = true;
  }

  // OpenCode
  JsonVariantConst oc = payload["opencode"];
  if (isObject(oc)) {
    OpenCodeView& o = state.opencode;
    const char* st = oc["status"] | "unknown";
    strncpy(o.status, st, sizeof(o.status)-1); o.status[sizeof(o.status)-1]='\0';
    o.stale = oc["stale"] | true;
    o.hasData = !oc["data"].isNull();
    copyStr(o.error, sizeof(o.error), oc["error"]);
    copyStr(o.updatedAt, sizeof(o.updatedAt), oc["updated_at"]);
    JsonVariantConst data = oc["data"];
    if (isObject(data)) {
      o.hasData = true;
      const char* dst = data["status"].as<const char*>();
      if (dst) { strncpy(o.status, dst, sizeof(o.status)-1); o.status[sizeof(o.status)-1]='\0'; }
      JsonVariantConst session = data["session"];
      if (isObject(session)) copyStr(o.sessionTitle, sizeof(o.sessionTitle), session["title"]);
      else o.sessionTitle[0] = '\0';
      JsonVariantConst model = data["model"];
      if (isObject(model)) {
        copyStr(o.model.id, sizeof(o.model.id), model["id"]);
        copyStr(o.model.name, sizeof(o.model.name), model["name"]);
        copyStr(o.model.provider, sizeof(o.model.provider), model["provider"]);
        copyStr(o.model.variant, sizeof(o.model.variant), model["variant"]);
      } else {
        o.model = OpenCodeModelView();
      }
      JsonVariantConst ctx = data["context"];
      if (isObject(ctx)) {
        o.context.present = true;
        o.context.usedTokens = ctx["used_tokens"].isNull() ? -1 : (ctx["used_tokens"] | -1);
        o.context.maxTokens = ctx["max_tokens"].isNull() ? -1 : (ctx["max_tokens"] | -1);
        o.context.usedPercent = ctx["used_percent"].isNull() ? -1.0f : clampPercent(ctx["used_percent"] | 0.0f);
        o.context.remainingPercent = ctx["remaining_percent"].isNull() ? -1.0f : clampPercent(ctx["remaining_percent"] | 0.0f);
        o.context.estimated = ctx["estimated"] | true;
      } else {
        o.context = OpenCodeContextView();
      }
      o.quotaAvailable = !data["quota"].isNull();
      const char* upd = data["updated_at"].as<const char*>();
      if (upd) copyStr(o.updatedAt, sizeof(o.updatedAt), data["updated_at"]);
    }
  }

  state.lastStatusMs = millis();
  statusUpdated_ = true;
}
