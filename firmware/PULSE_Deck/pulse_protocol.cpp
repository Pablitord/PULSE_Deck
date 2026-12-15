#include "pulse_protocol.h"
#include "pulse_ui.h"
#include <string.h>
#include <time.h>

namespace {
static bool isObject(JsonVariantConst v) { return v.is<JsonObjectConst>(); }

static const char* safeStr(JsonVariantConst v, const char* fallback = "") {
  const char* s = v.as<const char*>();
  return s ? s : fallback;
}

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

void PulseSerialProtocol::parseIsoUtc(const char* iso, PulseClock& clock) {
  // Expected: 2026-12-14T23:04:07.123456-05:00 or Z
  if (!iso || strlen(iso) < 19) return;
  int y=0,mo=0,d=0,h=0,mi=0,s=0;
  if (sscanf(iso, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return;
  // Parse timezone offset if present.
  int tzSign = 0, tzH = 0, tzM = 0;
  const char* tz = nullptr;
  const char* plus = strrchr(iso, '+');
  const char* minus = strrchr(iso, '-');
  // minus may appear in date; timezone minus appears at pos >= 19
  if (plus && plus - iso >= 19) { tz = plus; tzSign = 1; }
  else if (minus && minus - iso >= 19) { tz = minus; tzSign = -1; }
  if (tz && strlen(tz) >= 6) {
    tzH = atoi(tz + 1);
    tzM = atoi(tz + 4);
  } else if (iso[strlen(iso)-1] == 'Z') {
    tzSign = 0; tzH = 0; tzM = 0;
  }

  tm t = {};
  t.tm_year = y - 1900;
  t.tm_mon = mo - 1;
  t.tm_mday = d;
  t.tm_hour = h;
  t.tm_min = mi;
  t.tm_sec = s;
  // Convert parsed local time with offset to epoch, then back to local by applying same offset.
  // mktime uses local system timezone; to avoid that, compute epoch manually in UTC then add offset back.
  // Manual UTC epoch:
  auto daysFromCivil = [](int y_, unsigned m_, unsigned d_) -> int64_t {
    y_ -= m_ <= 2;
    const int era = (y_ >= 0 ? y_ : y_ - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y_ - era * 400);
    const unsigned doy = (153 * (m_ + (m_ > 2 ? -3 : 9)) + 2) / 5 + d_ - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
  };
  int64_t days = daysFromCivil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d));
  int64_t utcSeconds = days * 86400LL + h * 3600LL + mi * 60LL + s;
  int64_t offsetSeconds = static_cast<int64_t>(tzSign) * (tzH * 3600LL + tzM * 60LL);
  int64_t localSeconds = utcSeconds + offsetSeconds; // display in agent-local time
  // Convert localSeconds back to civil date/time (UTC representation of local wall clock).
  auto civilFromDays = [](int64_t z, int& yy, unsigned& mm, unsigned& dd) {
    z += 719468;
    const int era = static_cast<int>((z >= 0 ? z : z - 146096) / 146097);
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
    yy = static_cast<int>(yoe) + era * 400;
    const unsigned doy = doe - (365*yoe + yoe/4 - yoe/100);
    const unsigned mp = (5*doy + 2)/153;
    dd = doy - (153*mp+2)/5 + 1;
    mm = mp + (mp < 10 ? 3 : -9);
    yy += (mm <= 2);
  };
  if (localSeconds < 0) localSeconds = 0;
  int yy; unsigned mm, dd;
  civilFromDays(localSeconds / 86400LL, yy, mm, dd);
  int64_t sod = localSeconds % 86400LL;
  clock.year = static_cast<int16_t>(yy);
  clock.month = static_cast<int8_t>(mm);
  clock.day = static_cast<int8_t>(dd);
  clock.hour = static_cast<int8_t>(sod / 3600);
  clock.minute = static_cast<int8_t>((sod % 3600) / 60);
  clock.second = static_cast<int8_t>(sod % 60);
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
  DeserializationError err = deserializeJson(doc, p, n, DeserializationOption::Filter(filter));
  if (err) {
    // Try smaller/no-filter parse for simple messages.
    doc.clear();
    err = deserializeJson(doc, p, n);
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
  if (!isObject(src)) { out.present = false; return; }
  if (src["remaining_percent"].isNull() && src["used_percent"].isNull()) { out.present = false; return; }
  out.present = true;
  out.usedPercent = clampPercent(src["used_percent"] | 0.0f);
  out.remainingPercent = clampPercent(src["remaining_percent"] | 0.0f);
  out.windowMinutes = src["window_minutes"] | 0;
  const char* r = src["resets_at"].as<const char*>();
  if (r) { strncpy(out.resetsAt, r, sizeof(out.resetsAt)-1); out.resetsAt[sizeof(out.resetsAt)-1]='\0'; }
  else out.resetsAt[0] = '\0';
}

void PulseSerialProtocol::handleJson(JsonDocument& doc, DeckState& state, PulseClock& clock) {
  const int v = doc["v"] | 0;
  const char* type = doc["type"] | "";
  if (v != PULSE_PROTOCOL_VERSION || !type[0]) {
    state.rxErrors++;
    return;
  }
  state.rxMessages++;
  state.lastMessageMs = millis();
  state.agentSeen = true;
  state.agentOnline = true;

  const char* ts = doc["ts"].as<const char*>();
  if (ts) parseIsoUtc(ts, clock), clockUpdated_ = true;

  JsonVariantConst payload = doc["payload"];
  if (strcmp(type, "status") == 0) {
    handleStatus(payload, state, clock);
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

void PulseSerialProtocol::handleStatus(JsonVariantConst payload, DeckState& state, PulseClock& clock) {
  if (!isObject(payload)) { state.rxErrors++; return; }

  const char* agentVersion = payload["version"].as<const char*>();
  if (agentVersion) copyStr(state.lastAgentVersion, sizeof(state.lastAgentVersion), payload["version"]);

  // Codex
  JsonVariantConst codex = payload["codex"];
  if (isObject(codex)) {
    CodexView& c = state.codex;
    const char* st = codex["status"] | "unknown";
    strncpy(c.status, st, sizeof(c.status)-1); c.status[sizeof(c.status)-1]='\0';
    c.stale = codex["stale"] | true;
    c.hasData = !codex["data"].isNull();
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
    } else {
      c.primary.present = false;
      c.secondary.present = false;
      c.plan[0] = '\0';
    }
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
