#include "pulse_ui.h"
#include <stdio.h>
#include <string.h>
#include "pulse_panel.h"
#include "pulse_touch.h"

namespace PulseUi {
namespace {

enum ScreenId : uint8_t { SCR_HOME = 0, SCR_MONITOR = 1, SCR_APPS = 2, SCR_SETTINGS = 3 };

struct Palette {
  static constexpr uint32_t BG = 0x0A0F0C;
  static constexpr uint32_t SURFACE = 0x141A17;
  static constexpr uint32_t SURFACE2 = 0x1A2320;
  static constexpr uint32_t LINE = 0x2A3A32;
  static constexpr uint32_t TEXT = 0xF3F7F4;
  static constexpr uint32_t MUTED = 0x93A39A;
  static constexpr uint32_t GREEN = 0x39D98A;
  static constexpr uint32_t AMBER = 0xF2C94C;
  static constexpr uint32_t RED = 0xF06A6A;
  static constexpr uint32_t BLUE = 0x5DA9FF;
  static constexpr uint32_t CYAN = 0x53D6C3;
};

static inline lv_color_t c(uint32_t hex) { return lv_color_hex(hex); }

lv_disp_draw_buf_t drawBuf_;
lv_color_t buf1_[PULSE_SCREEN_W * 20];
lv_disp_drv_t dispDrv_;
lv_indev_drv_t indevDrv_;

ScreenId current_ = SCR_HOME;
bool dirty_ = true;
uint8_t brightness_ = 100;
uint8_t sleepOpt_ = 0; // automatic sleep disabled during diagnostics
uint32_t lastActivityMs_ = 0;
bool sleeping_ = false;
bool diagnostic_ = false;
lv_obj_t* diagnosticScreen_ = nullptr;
lv_obj_t* diagnosticMarker_ = nullptr;
lv_obj_t* diagnosticText_ = nullptr;
uint32_t inputReads_ = 0, inputPresses_ = 0, inputReleases_ = 0, buttonEvents_ = 0;
bool lastInputPressed_ = false;

// shared
lv_obj_t* barTime_ = nullptr;
lv_obj_t* barDate_ = nullptr;
lv_obj_t* barUsb_ = nullptr;
lv_obj_t* footerHint_ = nullptr;

// screens
lv_obj_t* scrHome_ = nullptr;
lv_obj_t* scrMonitor_ = nullptr;
lv_obj_t* scrApps_ = nullptr;
lv_obj_t* scrSettings_ = nullptr;

// home
lv_obj_t* homeClock_ = nullptr;
lv_obj_t* homeDate_ = nullptr;
lv_obj_t* homeConnDot_ = nullptr;
lv_obj_t* homeConnLabel_ = nullptr;
lv_obj_t* homeCodexMini_ = nullptr;
lv_obj_t* homeOpenCodeMini_ = nullptr;

// monitor
lv_obj_t* codexStatus_ = nullptr;
lv_obj_t* codexPlan_ = nullptr;
lv_obj_t* codexPrimaryLabel_ = nullptr;
lv_obj_t* codexPrimaryBar_ = nullptr;
lv_obj_t* codexPrimaryValue_ = nullptr;
lv_obj_t* codexPrimaryReset_ = nullptr;
lv_obj_t* codexSecondaryLabel_ = nullptr;
lv_obj_t* codexSecondaryBar_ = nullptr;
lv_obj_t* codexSecondaryValue_ = nullptr;
lv_obj_t* codexSecondaryReset_ = nullptr;
lv_obj_t* codexError_ = nullptr;

lv_obj_t* ocStatus_ = nullptr;
lv_obj_t* ocModel_ = nullptr;
lv_obj_t* ocProvider_ = nullptr;
lv_obj_t* ocVariant_ = nullptr;
lv_obj_t* ocSession_ = nullptr;
lv_obj_t* ocContextLabel_ = nullptr;
lv_obj_t* ocContextBar_ = nullptr;
lv_obj_t* ocContextValue_ = nullptr;
lv_obj_t* ocQuotaLabel_ = nullptr;
lv_obj_t* ocError_ = nullptr;

// apps
lv_obj_t* appsToast_ = nullptr;
uint32_t toastUntilMs_ = 0;

// settings
lv_obj_t* settingsBrightValue_ = nullptr;
lv_obj_t* settingsBrightSlider_ = nullptr;
lv_obj_t* settingsSleepValue_ = nullptr;
lv_obj_t* settingsConn_ = nullptr;
lv_obj_t* settingsInfo_ = nullptr;
lv_obj_t* settingsAgent_ = nullptr;

// cached strings/values to avoid unnecessary redraw
char lastClock_[16] = "";
char lastDate_[24] = "";
char lastUsb_[24] = "";
char lastHomeClock_[16] = "";
char lastHomeDate_[24] = "";
char lastHomeConn_[40] = "";
char lastHomeCodex_[64] = "";
char lastHomeOC_[64] = "";
char lastCodexStatus_[40] = "";
char lastCodexPlan_[32] = "";
char lastCodexPVal_[48] = "";
char lastCodexPReset_[64] = "";
char lastCodexSVal_[48] = "";
char lastCodexSReset_[64] = "";
char lastCodexErr_[96] = "";
int lastCodexPBar_ = -1;
int lastCodexSBar_ = -1;
char lastOcStatus_[40] = "";
char lastOcModel_[72] = "";
char lastOcProvider_[72] = "";
char lastOcVariant_[48] = "";
char lastOcSession_[72] = "";
char lastOcCtxVal_[72] = "";
char lastOcQuota_[64] = "";
char lastOcErr_[96] = "";
int lastOcCtxBar_ = -1;
char lastSettingsConn_[96] = "";
char lastSettingsAgent_[96] = "";

const char* sleepLabels_[] = {"Nunca", "30 s", "1 min", "5 min"};

static void setLabel(lv_obj_t* obj, const char* text, char* cache, size_t cacheSize) {
  if (!obj || !text) return;
  if (cache && cacheSize > 0) {
    if (strncmp(cache, text, cacheSize) == 0) return;
    strncpy(cache, text, cacheSize - 1);
    cache[cacheSize - 1] = '\0';
  }
  lv_label_set_text(obj, text);
}

static void setBar(lv_obj_t* bar, int value, int& cache) {
  if (!bar) return;
  if (value < 0) value = 0;
  if (value > 100) value = 100;
  if (cache == value) return;
  cache = value;
  lv_bar_set_value(bar, value, LV_ANIM_OFF);
}

static lv_color_t statusColor(const char* status, bool stale) {
  if (stale) return c(Palette::AMBER);
  if (strcmp(status, "active") == 0 || strcmp(status, "online") == 0) return c(Palette::GREEN);
  if (strcmp(status, "idle") == 0) return c(Palette::BLUE);
  if (strcmp(status, "offline") == 0 || strcmp(status, "error") == 0) return c(Palette::RED);
  return c(Palette::MUTED);
}

static void makeCard(lv_obj_t* parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h) {
  lv_obj_set_size(parent, w, h);
  lv_obj_set_pos(parent, x, y);
  lv_obj_set_style_bg_color(parent, c(Palette::SURFACE), 0);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(parent, c(Palette::LINE), 0);
  lv_obj_set_style_border_width(parent, 1, 0);
  lv_obj_set_style_radius(parent, 10, 0);
  lv_obj_set_style_pad_all(parent, 8, 0);
  lv_obj_clear_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, uint32_t color, const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, c(color), 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
  return l;
}

static void countButton(lv_event_t*) { ++buttonEvents_; }

static lv_obj_t* makeButton(lv_obj_t* parent, const char* text, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, lv_event_cb_t cb, intptr_t userData = 0) {
  lv_obj_t* btn = lv_btn_create(parent);
  lv_obj_set_pos(btn, x, y);
  lv_obj_set_size(btn, w, h);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(userData));
  lv_obj_add_event_cb(btn, countButton, LV_EVENT_CLICKED, nullptr);
  lv_obj_set_style_bg_color(btn, c(Palette::SURFACE2), 0);
  lv_obj_set_style_bg_color(btn, c(Palette::GREEN), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(btn, c(Palette::LINE), 0);
  lv_obj_set_style_border_width(btn, 1, 0);
  lv_obj_set_style_radius(btn, 8, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* l = lv_label_create(btn);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(l, c(Palette::TEXT), 0);
  lv_obj_set_style_text_color(l, c(Palette::BG), LV_STATE_PRESSED);
  lv_obj_center(l);
  return btn;
}

static void showScreen(ScreenId id);

static void navEvent(lv_event_t* e) {
  const intptr_t id = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
  showScreen(static_cast<ScreenId>(id));
}

static void hideAllScreens() {
  lv_obj_add_flag(scrHome_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(scrMonitor_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(scrApps_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(scrSettings_, LV_OBJ_FLAG_HIDDEN);
}

static void showScreen(ScreenId id) {
  current_ = id;
  hideAllScreens();
  lv_obj_t* target = scrHome_;
  if (id == SCR_MONITOR) target = scrMonitor_;
  else if (id == SCR_APPS) target = scrApps_;
  else if (id == SCR_SETTINGS) target = scrSettings_;
  lv_obj_clear_flag(target, LV_OBJ_FLAG_HIDDEN);
  dirty_ = true;
}

static void formatReset(char* out, size_t outSize, const char* iso) {
  if (!out || outSize == 0) return;
  if (!iso || !iso[0]) { snprintf(out, outSize, "Reset: --"); return; }
  // ISO local: YYYY-MM-DDTHH:MM:SS...
  int y=0,mo=0,d=0,h=0,mi=0,s=0;
  if (sscanf(iso, "%d-%d-%dT%d:%d:%d", &y,&mo,&d,&h,&mi,&s) == 6) {
    snprintf(out, outSize, "Reset: %02d/%02d %02d:%02d", d, mo, h, mi);
  } else {
    snprintf(out, outSize, "Reset: %s", iso);
  }
}

static void formatClock(char* out, size_t outSize, const PulseClock& clk) {
  if (!clk.valid) { snprintf(out, outSize, "--:--:--"); return; }
  // compute current wall clock from synced millis
  uint32_t elapsed = (millis() - clk.syncedMillis) / 1000U;
  int64_t base = static_cast<int64_t>(clk.hour) * 3600 + static_cast<int64_t>(clk.minute) * 60 + clk.second + elapsed;
  int hour = static_cast<int>((base / 3600) % 24);
  int min = static_cast<int>((base / 60) % 60);
  int sec = static_cast<int>(base % 60);
  snprintf(out, outSize, "%02d:%02d:%02d", hour, min, sec);
}

static void formatDate(char* out, size_t outSize, const PulseClock& clk) {
  if (!clk.valid) { snprintf(out, outSize, "Sin hora del agente"); return; }
  // simple day rollover display (good enough; agent refreshes often)
  uint32_t elapsed = (millis() - clk.syncedMillis) / 1000U;
  int64_t totalSec = static_cast<int64_t>(clk.hour) * 3600 + clk.minute * 60 + clk.second + elapsed;
  int dayOffset = static_cast<int>(totalSec / 86400);
  (void)dayOffset; // keep simple: show synced date
  static const char* months[] = {"", "ene","feb","mar","abr","may","jun","jul","ago","sep","oct","nov","dic"};
  const char* mon = (clk.month >=1 && clk.month <=12) ? months[clk.month] : "---";
  snprintf(out, outSize, "%02d %s %04d", clk.day, mon, clk.year);
}

void buildTopBar(lv_obj_t* parent) {
  lv_obj_t* bar = lv_obj_create(parent);
  lv_obj_set_size(bar, 320, 28);
  lv_obj_set_pos(bar, 0, 0);
  lv_obj_set_style_bg_color(bar, c(Palette::SURFACE), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_radius(bar, 0, 0);
  lv_obj_set_style_pad_left(bar, 8, 0);
  lv_obj_set_style_pad_right(bar, 8, 0);
  lv_obj_set_style_pad_top(bar, 4, 0);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

  barTime_ = makeLabel(bar, &lv_font_montserrat_14, Palette::TEXT, "--:--:--");
  lv_obj_set_pos(barTime_, 0, 2);

  barDate_ = makeLabel(bar, &lv_font_montserrat_12, Palette::MUTED, "Sin hora del agente");
  lv_obj_set_pos(barDate_, 74, 4);

  barUsb_ = makeLabel(bar, &lv_font_montserrat_12, Palette::MUTED, "USB: --");
  lv_obj_align(barUsb_, LV_ALIGN_TOP_RIGHT, 0, 4);
}

void buildNav(lv_obj_t* parent) {
  makeButton(parent, "Inicio", 6, 206, 72, 28, navEvent, SCR_HOME);
  makeButton(parent, "IA", 84, 206, 72, 28, navEvent, SCR_MONITOR);
  makeButton(parent, "Apps", 162, 206, 72, 28, navEvent, SCR_APPS);
  makeButton(parent, "Ajustes", 240, 206, 74, 28, navEvent, SCR_SETTINGS);
}

static void buildHome(lv_obj_t* parent) {
  scrHome_ = lv_obj_create(parent);
  lv_obj_set_size(scrHome_, 320, 178);
  lv_obj_set_pos(scrHome_, 0, 28);
  lv_obj_set_style_bg_color(scrHome_, c(Palette::BG), 0);
  lv_obj_set_style_bg_opa(scrHome_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(scrHome_, 0, 0);
  lv_obj_set_style_pad_all(scrHome_, 8, 0);
  lv_obj_clear_flag(scrHome_, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* clockCard = lv_obj_create(scrHome_);
  makeCard(clockCard, 0, 0, 196, 78);
  makeLabel(clockCard, &lv_font_montserrat_12, Palette::MUTED, "PULSE DECK");
  homeClock_ = makeLabel(clockCard, &lv_font_montserrat_28, Palette::TEXT, "--:--:--");
  lv_obj_set_pos(homeClock_, 0, 16);
  homeDate_ = makeLabel(clockCard, &lv_font_montserrat_14, Palette::MUTED, "Sin hora del agente");
  lv_obj_set_pos(homeDate_, 0, 52);

  lv_obj_t* connCard = lv_obj_create(scrHome_);
  makeCard(connCard, 204, 0, 100, 78);
  makeLabel(connCard, &lv_font_montserrat_12, Palette::MUTED, "USB");
  homeConnDot_ = lv_obj_create(connCard);
  lv_obj_set_size(homeConnDot_, 10, 10);
  lv_obj_set_pos(homeConnDot_, 0, 24);
  lv_obj_set_style_radius(homeConnDot_, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(homeConnDot_, c(Palette::RED), 0);
  lv_obj_set_style_bg_opa(homeConnDot_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(homeConnDot_, 0, 0);
  homeConnLabel_ = makeLabel(connCard, &lv_font_montserrat_14, Palette::TEXT, "Sin agente");
  lv_obj_set_pos(homeConnLabel_, 16, 20);
  lv_obj_set_width(homeConnLabel_, 76);
  lv_label_set_long_mode(homeConnLabel_, LV_LABEL_LONG_WRAP);
  makeLabel(connCard, &lv_font_montserrat_12, Palette::MUTED, "COM14");
  lv_obj_set_pos(lv_obj_get_child(connCard, -1), 0, 54);

  lv_obj_t* codexCard = lv_obj_create(scrHome_);
  makeCard(codexCard, 0, 86, 148, 56);
  makeLabel(codexCard, &lv_font_montserrat_12, Palette::MUTED, "CODEX");
  homeCodexMini_ = makeLabel(codexCard, &lv_font_montserrat_14, Palette::TEXT, "Sin datos");
  lv_obj_set_pos(homeCodexMini_, 0, 20);
  lv_obj_set_width(homeCodexMini_, 132);

  lv_obj_t* ocCard = lv_obj_create(scrHome_);
  makeCard(ocCard, 156, 86, 148, 56);
  makeLabel(ocCard, &lv_font_montserrat_12, Palette::MUTED, "OPENCODE");
  homeOpenCodeMini_ = makeLabel(ocCard, &lv_font_montserrat_14, Palette::TEXT, "Sin datos");
  lv_obj_set_pos(homeOpenCodeMini_, 0, 20);
  lv_obj_set_width(homeOpenCodeMini_, 132);

  makeButton(scrHome_, "Monitor IA", 0, 140, 98, 22, navEvent, SCR_MONITOR);
  makeButton(scrHome_, "Apps", 103, 140, 98, 22, navEvent, SCR_APPS);
  makeButton(scrHome_, "Spotify", 206, 140, 98, 22, navEvent, SCR_APPS);
}

static lv_obj_t* makeBar(lv_obj_t* parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, uint32_t color) {
  lv_obj_t* bar = lv_bar_create(parent);
  lv_obj_set_pos(bar, x, y);
  lv_obj_set_size(bar, w, h);
  lv_bar_set_range(bar, 0, 100);
  lv_bar_set_value(bar, 0, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(bar, c(Palette::BG), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_color(bar, c(Palette::LINE), LV_PART_MAIN);
  lv_obj_set_style_border_width(bar, 1, LV_PART_MAIN);
  lv_obj_set_style_radius(bar, 4, LV_PART_MAIN);
  lv_obj_set_style_bg_color(bar, c(color), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_radius(bar, 4, LV_PART_INDICATOR);
  return bar;
}

static void buildMonitor(lv_obj_t* parent) {
  scrMonitor_ = lv_obj_create(parent);
  lv_obj_set_size(scrMonitor_, 320, 178);
  lv_obj_set_pos(scrMonitor_, 0, 28);
  lv_obj_set_style_bg_color(scrMonitor_, c(Palette::BG), 0);
  lv_obj_set_style_bg_opa(scrMonitor_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(scrMonitor_, 0, 0);
  lv_obj_set_style_pad_all(scrMonitor_, 6, 0);
  lv_obj_clear_flag(scrMonitor_, LV_OBJ_FLAG_SCROLLABLE);

  // Codex card (left)
  lv_obj_t* codex = lv_obj_create(scrMonitor_);
  makeCard(codex, 0, 0, 152, 166);
  makeLabel(codex, &lv_font_montserrat_12, Palette::MUTED, "CODEX");
  codexStatus_ = makeLabel(codex, &lv_font_montserrat_12, Palette::MUTED, "sin datos");
  lv_obj_set_pos(codexStatus_, 52, 0);
  codexPlan_ = makeLabel(codex, &lv_font_montserrat_12, Palette::MUTED, "Plan: --");
  lv_obj_set_pos(codexPlan_, 0, 16);

  codexPrimaryLabel_ = makeLabel(codex, &lv_font_montserrat_12, Palette::TEXT, "5 horas");
  lv_obj_set_pos(codexPrimaryLabel_, 0, 34);
  codexPrimaryValue_ = makeLabel(codex, &lv_font_montserrat_12, Palette::GREEN, "--");
  lv_obj_set_pos(codexPrimaryValue_, 84, 34);
  lv_obj_set_width(codexPrimaryValue_, 60);
  lv_obj_set_style_text_align(codexPrimaryValue_, LV_TEXT_ALIGN_RIGHT, 0);
  codexPrimaryBar_ = makeBar(codex, 0, 50, 136, 10, Palette::GREEN);
  codexPrimaryReset_ = makeLabel(codex, &lv_font_montserrat_10, Palette::MUTED, "Reset: --");
  lv_obj_set_pos(codexPrimaryReset_, 0, 62);
  lv_obj_set_width(codexPrimaryReset_, 136);

  codexSecondaryLabel_ = makeLabel(codex, &lv_font_montserrat_12, Palette::TEXT, "Semanal");
  lv_obj_set_pos(codexSecondaryLabel_, 0, 82);
  codexSecondaryValue_ = makeLabel(codex, &lv_font_montserrat_12, Palette::GREEN, "--");
  lv_obj_set_pos(codexSecondaryValue_, 84, 82);
  lv_obj_set_width(codexSecondaryValue_, 60);
  lv_obj_set_style_text_align(codexSecondaryValue_, LV_TEXT_ALIGN_RIGHT, 0);
  codexSecondaryBar_ = makeBar(codex, 0, 98, 136, 10, Palette::CYAN);
  codexSecondaryReset_ = makeLabel(codex, &lv_font_montserrat_10, Palette::MUTED, "Reset: --");
  lv_obj_set_pos(codexSecondaryReset_, 0, 110);
  lv_obj_set_width(codexSecondaryReset_, 136);

  codexError_ = makeLabel(codex, &lv_font_montserrat_10, Palette::RED, "");
  lv_obj_set_pos(codexError_, 0, 128);
  lv_obj_set_width(codexError_, 136);
  lv_label_set_long_mode(codexError_, LV_LABEL_LONG_CLIP);

  // OpenCode card (right)
  lv_obj_t* oc = lv_obj_create(scrMonitor_);
  makeCard(oc, 156, 0, 152, 166);
  makeLabel(oc, &lv_font_montserrat_12, Palette::MUTED, "OPENCODE");
  ocStatus_ = makeLabel(oc, &lv_font_montserrat_12, Palette::MUTED, "sin datos");
  lv_obj_set_pos(ocStatus_, 64, 0);
  ocModel_ = makeLabel(oc, &lv_font_montserrat_14, Palette::TEXT, "Modelo: --");
  lv_obj_set_pos(ocModel_, 0, 18);
  lv_obj_set_width(ocModel_, 136);
  ocProvider_ = makeLabel(oc, &lv_font_montserrat_12, Palette::MUTED, "Proveedor: --");
  lv_obj_set_pos(ocProvider_, 0, 38);
  lv_obj_set_width(ocProvider_, 136);
  ocVariant_ = makeLabel(oc, &lv_font_montserrat_12, Palette::MUTED, "Variante: --");
  lv_obj_set_pos(ocVariant_, 0, 54);
  lv_obj_set_width(ocVariant_, 136);
  ocSession_ = makeLabel(oc, &lv_font_montserrat_10, Palette::MUTED, "Sesion: --");
  lv_obj_set_pos(ocSession_, 0, 70);
  lv_obj_set_width(ocSession_, 136);

  ocContextLabel_ = makeLabel(oc, &lv_font_montserrat_12, Palette::TEXT, "Contexto (estimado)");
  lv_obj_set_pos(ocContextLabel_, 0, 88);
  ocContextValue_ = makeLabel(oc, &lv_font_montserrat_10, Palette::CYAN, "-- / -- (--%)");
  lv_obj_set_pos(ocContextValue_, 0, 104);
  lv_obj_set_width(ocContextValue_, 136);
  ocContextBar_ = makeBar(oc, 0, 118, 136, 10, Palette::CYAN);

  ocQuotaLabel_ = makeLabel(oc, &lv_font_montserrat_10, Palette::MUTED, "Cuota proveedor: no disponible");
  lv_obj_set_pos(ocQuotaLabel_, 0, 132);
  lv_obj_set_width(ocQuotaLabel_, 136);

  ocError_ = makeLabel(oc, &lv_font_montserrat_10, Palette::RED, "");
  lv_obj_set_pos(ocError_, 0, 146);
  lv_obj_set_width(ocError_, 136);
  lv_label_set_long_mode(ocError_, LV_LABEL_LONG_CLIP);
}

static void appEvent(lv_event_t* e) {
  const char* name = static_cast<const char*>(lv_event_get_user_data(e));
  if (!appsToast_ || !name) return;
  char msg[64];
  snprintf(msg, sizeof(msg), "%s: demo (sin accion)", name);
  lv_label_set_text(appsToast_, msg);
  lv_obj_clear_flag(appsToast_, LV_OBJ_FLAG_HIDDEN);
  toastUntilMs_ = millis() + 1500;
}

static void buildApps(lv_obj_t* parent) {
  scrApps_ = lv_obj_create(parent);
  lv_obj_set_size(scrApps_, 320, 178);
  lv_obj_set_pos(scrApps_, 0, 28);
  lv_obj_set_style_bg_color(scrApps_, c(Palette::BG), 0);
  lv_obj_set_style_bg_opa(scrApps_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(scrApps_, 0, 0);
  lv_obj_set_style_pad_all(scrApps_, 6, 0);
  lv_obj_clear_flag(scrApps_, LV_OBJ_FLAG_SCROLLABLE);

  static const char* names[8] = {"Codex", "OpenCode", "Edge", "Word", "VS Code", "Spotify", "Terminal", "Explorador"};
  for (int i = 0; i < 8; ++i) {
    const int col = i % 4;
    const int row = i / 4;
    makeButton(scrApps_, names[i], col * 77, row * 58 + 8, 73, 50, appEvent, reinterpret_cast<intptr_t>(names[i]));
  }

  appsToast_ = makeLabel(scrApps_, &lv_font_montserrat_12, Palette::GREEN, "");
  lv_obj_set_pos(appsToast_, 4, 136);
  lv_obj_set_width(appsToast_, 300);
  lv_obj_add_flag(appsToast_, LV_OBJ_FLAG_HIDDEN);
}

static void brightnessEvent(lv_event_t* e) {
  lv_obj_t* slider = static_cast<lv_obj_t*>(lv_event_get_target(e));
  const int32_t v = lv_slider_get_value(slider);
  brightness_ = static_cast<uint8_t>(v);
  Panel::setBacklight(brightness_);
  char buf[16];
  snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(brightness_));
  lv_label_set_text(settingsBrightValue_, buf);
  onUserActivity();
}

static void sleepEvent(lv_event_t* e) {
  const intptr_t dir = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
  int next = static_cast<int>(sleepOpt_) + static_cast<int>(dir);
  if (next < 0) next = static_cast<int>(PULSE_SLEEP_OPTION_COUNT) - 1;
  if (next >= static_cast<int>(PULSE_SLEEP_OPTION_COUNT)) next = 0;
  sleepOpt_ = static_cast<uint8_t>(next);
  lv_label_set_text(settingsSleepValue_, sleepLabels_[sleepOpt_]);
  onUserActivity();
}

static void wakeEvent(lv_event_t* e) {
  (void)e;
  onUserActivity();
}

static void buildSettings(lv_obj_t* parent) {
  scrSettings_ = lv_obj_create(parent);
  lv_obj_set_size(scrSettings_, 320, 178);
  lv_obj_set_pos(scrSettings_, 0, 28);
  lv_obj_set_style_bg_color(scrSettings_, c(Palette::BG), 0);
  lv_obj_set_style_bg_opa(scrSettings_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(scrSettings_, 0, 0);
  lv_obj_set_style_pad_all(scrSettings_, 6, 0);
  lv_obj_clear_flag(scrSettings_, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* left = lv_obj_create(scrSettings_);
  makeCard(left, 0, 0, 152, 166);
  makeLabel(left, &lv_font_montserrat_12, Palette::MUTED, "AJUSTES");

  makeLabel(left, &lv_font_montserrat_14, Palette::TEXT, "Brillo");
  lv_obj_set_pos(lv_obj_get_child(left, -1), 0, 22);
  settingsBrightValue_ = makeLabel(left, &lv_font_montserrat_14, Palette::GREEN, "80%");
  lv_obj_set_pos(settingsBrightValue_, 100, 22);
  settingsBrightSlider_ = lv_slider_create(left);
  lv_obj_set_pos(settingsBrightSlider_, 0, 44);
  lv_obj_set_size(settingsBrightSlider_, 136, 10);
  lv_slider_set_range(settingsBrightSlider_, 10, 100);
  lv_slider_set_value(settingsBrightSlider_, brightness_, LV_ANIM_OFF);
  lv_obj_add_event_cb(settingsBrightSlider_, brightnessEvent, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_state(settingsBrightSlider_, LV_STATE_DISABLED);
  lv_obj_set_style_bg_color(settingsBrightSlider_, c(Palette::BG), LV_PART_MAIN);
  lv_obj_set_style_bg_color(settingsBrightSlider_, c(Palette::GREEN), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(settingsBrightSlider_, c(Palette::TEXT), LV_PART_KNOB);
  lv_obj_set_style_pad_all(settingsBrightSlider_, 2, LV_PART_KNOB);

  makeLabel(left, &lv_font_montserrat_14, Palette::TEXT, "Suspension");
  lv_obj_set_pos(lv_obj_get_child(left, -1), 0, 68);
  lv_obj_add_state(makeButton(left, "<", 0, 90, 34, 28, sleepEvent, -1), LV_STATE_DISABLED);
  settingsSleepValue_ = makeLabel(left, &lv_font_montserrat_14, Palette::TEXT, sleepLabels_[sleepOpt_]);
  lv_obj_set_pos(settingsSleepValue_, 48, 94);
  lv_obj_add_state(makeButton(left, ">", 102, 90, 34, 28, sleepEvent, 1), LV_STATE_DISABLED);

  makeLabel(left, &lv_font_montserrat_10, Palette::MUTED, "Bloqueado para prueba");
  lv_obj_set_pos(lv_obj_get_child(left, -1), 0, 128);

  lv_obj_t* right = lv_obj_create(scrSettings_);
  makeCard(right, 156, 0, 152, 166);
  makeLabel(right, &lv_font_montserrat_12, Palette::MUTED, "ESTADO / DISPOSITIVO");
  settingsConn_ = makeLabel(right, &lv_font_montserrat_12, Palette::TEXT, "USB: --\nAgente: --");
  lv_obj_set_pos(settingsConn_, 0, 20);
  lv_obj_set_width(settingsConn_, 136);
  lv_label_set_long_mode(settingsConn_, LV_LABEL_LONG_WRAP);

  settingsAgent_ = makeLabel(right, &lv_font_montserrat_10, Palette::MUTED, "Agent ver: --");
  lv_obj_set_pos(settingsAgent_, 0, 72);
  lv_obj_set_width(settingsAgent_, 136);

  settingsInfo_ = makeLabel(right, &lv_font_montserrat_10, Palette::MUTED, "Touch diagnostico");
  lv_obj_set_pos(settingsInfo_, 0, 96);
  lv_obj_set_width(settingsInfo_, 136);
  lv_label_set_long_mode(settingsInfo_, LV_LABEL_LONG_WRAP);
}

static void dispFlush(lv_disp_drv_t* disp, const lv_area_t* area, lv_color_t* color_p) {
  const int32_t w = (area->x2 - area->x1 + 1);
  const int32_t h = (area->y2 - area->y1 + 1);
  Panel::tft.startWrite();
  Panel::tft.setAddrWindow(area->x1, area->y1, w, h);
  Panel::tft.pushColors(reinterpret_cast<uint16_t*>(&color_p->full), w * h, true);
  Panel::tft.endWrite();
  lv_disp_flush_ready(disp);
}

static void touchRead(lv_indev_drv_t* indev, lv_indev_data_t* data) {
  (void)indev;
  uint16_t x = 0, y = 0;
  const bool pressed = Touch::read(x, y);
  ++inputReads_;
  if (pressed != lastInputPressed_) {
    if (pressed) ++inputPresses_; else ++inputReleases_;
    lastInputPressed_ = pressed;
  }
  if (pressed) {
    // wake-on-touch: register activity even while sleeping
    lastActivityMs_ = millis();
    if (sleeping_) {
      // wake and consume this touch so it doesn't press buttons accidentally
      sleeping_ = false;
      Panel::setSleeping(false);
      data->state = LV_INDEV_STATE_REL;
      dirty_ = true;
      return;
    }
    data->state = LV_INDEV_STATE_PR;
    data->point.x = x;
    data->point.y = y;
  } else {
    data->state = LV_INDEV_STATE_REL;
  }
}

static void buildUi() {
  lv_obj_t* root = lv_scr_act();
  lv_obj_set_style_pad_all(root, 0, 0);
  lv_obj_set_style_bg_color(root, c(Palette::BG), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

  buildTopBar(root);
  buildHome(root);
  buildMonitor(root);
  buildApps(root);
  buildSettings(root);
  buildNav(root);

  footerHint_ = makeLabel(root, &lv_font_montserrat_10, Palette::MUTED, "PULSE Deck | USB serial | sin IA");
  lv_obj_set_pos(footerHint_, 8, 194);
  showScreen(SCR_HOME);
}

static void diagnosticTarget(lv_event_t*) { }

static void buildTouchDiagnostic() {
  diagnosticScreen_ = lv_obj_create(lv_scr_act());
  lv_obj_set_size(diagnosticScreen_, 320, 240);
  lv_obj_set_pos(diagnosticScreen_, 0, 0);
  lv_obj_set_style_pad_all(diagnosticScreen_, 0, 0);
  lv_obj_set_style_border_width(diagnosticScreen_, 0, 0);
  lv_obj_set_style_radius(diagnosticScreen_, 0, 0);
  lv_obj_set_style_bg_color(diagnosticScreen_, c(Palette::BG), 0);
  lv_obj_clear_flag(diagnosticScreen_, LV_OBJ_FLAG_SCROLLABLE);
  makeButton(diagnosticScreen_, "1", 0, 0, 48, 48, diagnosticTarget);
  makeButton(diagnosticScreen_, "2", 272, 0, 48, 48, diagnosticTarget);
  makeButton(diagnosticScreen_, "3", 0, 192, 48, 48, diagnosticTarget);
  makeButton(diagnosticScreen_, "4", 272, 192, 48, 48, diagnosticTarget);
  makeButton(diagnosticScreen_, "5", 136, 96, 48, 48, diagnosticTarget);
  diagnosticText_ = makeLabel(diagnosticScreen_, &lv_font_montserrat_12,
                              Palette::TEXT, "DIAGNOSTICO TACTIL");
  lv_obj_set_pos(diagnosticText_, 55, 55);
  lv_obj_set_width(diagnosticText_, 210);
  lv_obj_clear_flag(diagnosticText_, LV_OBJ_FLAG_CLICKABLE);
  diagnosticMarker_ = lv_obj_create(diagnosticScreen_);
  lv_obj_set_size(diagnosticMarker_, 12, 12);
  lv_obj_set_style_radius(diagnosticMarker_, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(diagnosticMarker_, c(Palette::RED), 0);
  lv_obj_set_style_border_width(diagnosticMarker_, 0, 0);
  lv_obj_clear_flag(diagnosticMarker_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(diagnosticMarker_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(diagnosticScreen_, LV_OBJ_FLAG_HIDDEN);
}

static const char* statusText(const char* status, bool stale, bool hasData) {
  if (!hasData && (strcmp(status, "unknown") == 0 || status[0] == '\0')) return "sin datos";
  if (stale) return "desactualizado";
  return status;
}

static void updateTopBar(const DeckState& state, const PulseClock& clock) {
  char clk[16]; formatClock(clk, sizeof(clk), clock);
  setLabel(barTime_, clk, lastClock_, sizeof(lastClock_));
  char date[24]; formatDate(date, sizeof(date), clock);
  setLabel(barDate_, date, lastDate_, sizeof(lastDate_));

  char usb[32];
  if (state.agentOnline) snprintf(usb, sizeof(usb), "USB: agente OK");
  else if (state.agentSeen) snprintf(usb, sizeof(usb), "USB: desconectado");
  else snprintf(usb, sizeof(usb), "USB: esperando");
  setLabel(barUsb_, usb, lastUsb_, sizeof(lastUsb_));
  lv_obj_set_style_text_color(barUsb_, statusColor(state.agentOnline ? "online" : "offline", !state.agentOnline && state.agentSeen), 0);
}

static void updateHome(const DeckState& state, const PulseClock& clock) {
  char clk[16]; formatClock(clk, sizeof(clk), clock);
  setLabel(homeClock_, clk, lastHomeClock_, sizeof(lastHomeClock_));
  char date[24]; formatDate(date, sizeof(date), clock);
  setLabel(homeDate_, date, lastHomeDate_, sizeof(lastHomeDate_));

  const bool ok = state.agentOnline;
  const bool stale = state.agentSeen && !state.agentOnline;
  lv_obj_set_style_bg_color(homeConnDot_, ok ? c(Palette::GREEN) : (stale ? c(Palette::AMBER) : c(Palette::RED)), 0);
  char conn[40];
  if (ok) snprintf(conn, sizeof(conn), "Agente conectado");
  else if (stale) snprintf(conn, sizeof(conn), "Agente perdido");
  else snprintf(conn, sizeof(conn), "Esperando agente");
  setLabel(homeConnLabel_, conn, lastHomeConn_, sizeof(lastHomeConn_));

  char cm[64];
  if (state.codex.hasData && state.codex.primary.present) {
    snprintf(cm, sizeof(cm), "5h %.0f%%  Sem %.0f%%", state.codex.primary.remainingPercent, state.codex.secondary.remainingPercent);
  } else {
    snprintf(cm, sizeof(cm), "%s", statusText(state.codex.status, state.codex.stale, state.codex.hasData));
  }
  setLabel(homeCodexMini_, cm, lastHomeCodex_, sizeof(lastHomeCodex_));

  char om[64];
  if (state.opencode.hasData) {
    const char* name = state.opencode.model.name[0] ? state.opencode.model.name : (state.opencode.model.id[0] ? state.opencode.model.id : "--");
    if (state.opencode.context.present && state.opencode.context.usedPercent >= 0) {
      snprintf(om, sizeof(om), "%s %.0f%% ctx", name, state.opencode.context.usedPercent);
    } else {
      snprintf(om, sizeof(om), "%s", name);
    }
  } else {
    snprintf(om, sizeof(om), "%s", statusText(state.opencode.status, state.opencode.stale, state.opencode.hasData));
  }
  setLabel(homeOpenCodeMini_, om, lastHomeOC_, sizeof(lastHomeOC_));
}

static void updateCodex(const DeckState& state) {
  const CodexView& c = state.codex;
  char st[40];
  snprintf(st, sizeof(st), "%s%s", statusText(c.status, c.stale, c.hasData), c.stale && c.hasData ? " (cache)" : "");
  setLabel(codexStatus_, st, lastCodexStatus_, sizeof(lastCodexStatus_));
  lv_obj_set_style_text_color(codexStatus_, statusColor(c.status, c.stale), 0);

  char plan[32]; snprintf(plan, sizeof(plan), "Plan: %s", c.plan[0] ? c.plan : "--");
  setLabel(codexPlan_, plan, lastCodexPlan_, sizeof(lastCodexPlan_));

  if (c.primary.present) {
    char v[48];
    if (c.primary.remainingPercent >= 99.95f) snprintf(v, sizeof(v), "Completa");
    else snprintf(v, sizeof(v), "%.0f%% disp", c.primary.remainingPercent);
    setLabel(codexPrimaryValue_, v, lastCodexPVal_, sizeof(lastCodexPVal_));
    setBar(codexPrimaryBar_, static_cast<int>(c.primary.remainingPercent + 0.5f), lastCodexPBar_);
    char r[64]; formatReset(r, sizeof(r), c.primary.resetsAt);
    if (c.primary.remainingPercent >= 99.95f) {
      // Avoid misleading countdown when full.
      snprintf(r, sizeof(r), "Completa (sin cuenta)");
    }
    setLabel(codexPrimaryReset_, r, lastCodexPReset_, sizeof(lastCodexPReset_));
  } else {
    setLabel(codexPrimaryValue_, "--", lastCodexPVal_, sizeof(lastCodexPVal_));
    setBar(codexPrimaryBar_, 0, lastCodexPBar_);
    setLabel(codexPrimaryReset_, "Reset: --", lastCodexPReset_, sizeof(lastCodexPReset_));
  }

  if (c.secondary.present) {
    char v[48]; snprintf(v, sizeof(v), "%.0f%% disp", c.secondary.remainingPercent);
    setLabel(codexSecondaryValue_, v, lastCodexSVal_, sizeof(lastCodexSVal_));
    setBar(codexSecondaryBar_, static_cast<int>(c.secondary.remainingPercent + 0.5f), lastCodexSBar_);
    char r[64]; formatReset(r, sizeof(r), c.secondary.resetsAt);
    setLabel(codexSecondaryReset_, r, lastCodexSReset_, sizeof(lastCodexSReset_));
  } else {
    setLabel(codexSecondaryValue_, "--", lastCodexSVal_, sizeof(lastCodexSVal_));
    setBar(codexSecondaryBar_, 0, lastCodexSBar_);
    setLabel(codexSecondaryReset_, "Reset: --", lastCodexSReset_, sizeof(lastCodexSReset_));
  }

  setLabel(codexError_, c.error[0] ? c.error : "", lastCodexErr_, sizeof(lastCodexErr_));
}

static void updateOpenCode(const DeckState& state) {
  const OpenCodeView& o = state.opencode;
  char st[40];
  snprintf(st, sizeof(st), "%s%s", statusText(o.status, o.stale, o.hasData), o.stale && o.hasData ? " (cache)" : "");
  setLabel(ocStatus_, st, lastOcStatus_, sizeof(lastOcStatus_));
  lv_obj_set_style_text_color(ocStatus_, statusColor(o.status, o.stale), 0);

  const char* modelName = o.model.name[0] ? o.model.name : (o.model.id[0] ? o.model.id : "--");
  char model[72]; snprintf(model, sizeof(model), "Modelo: %s", modelName);
  setLabel(ocModel_, model, lastOcModel_, sizeof(lastOcModel_));
  char prov[72]; snprintf(prov, sizeof(prov), "Proveedor: %s", o.model.provider[0] ? o.model.provider : "--");
  setLabel(ocProvider_, prov, lastOcProvider_, sizeof(lastOcProvider_));
  char var[48]; snprintf(var, sizeof(var), "Variante: %s", o.model.variant[0] ? o.model.variant : "--");
  setLabel(ocVariant_, var, lastOcVariant_, sizeof(lastOcVariant_));
  char sess[72]; snprintf(sess, sizeof(sess), "Sesion: %s", o.sessionTitle[0] ? o.sessionTitle : "--");
  setLabel(ocSession_, sess, lastOcSession_, sizeof(lastOcSession_));

  if (o.context.present && o.context.maxTokens > 0 && o.context.usedTokens >= 0) {
    char cv[72];
    snprintf(cv, sizeof(cv), "%ld / %ld tok (%.1f%%)",
             static_cast<long>(o.context.usedTokens), static_cast<long>(o.context.maxTokens), o.context.usedPercent);
    setLabel(ocContextValue_, cv, lastOcCtxVal_, sizeof(lastOcCtxVal_));
    setBar(ocContextBar_, static_cast<int>(o.context.usedPercent + 0.5f), lastOcCtxBar_);
  } else {
    setLabel(ocContextValue_, "Sin datos de contexto", lastOcCtxVal_, sizeof(lastOcCtxVal_));
    setBar(ocContextBar_, 0, lastOcCtxBar_);
  }

  setLabel(ocQuotaLabel_, o.quotaAvailable ? "Cuota proveedor: disponible" : "Cuota proveedor: no disponible", lastOcQuota_, sizeof(lastOcQuota_));
  setLabel(ocError_, o.error[0] ? o.error : "", lastOcErr_, sizeof(lastOcErr_));
}

static void updateSettings(const DeckState& state) {
  char conn[128];
  const char* usb = state.agentOnline ? "Conectado" : (state.agentSeen ? "Desconectado (cache)" : "Esperando agente");
  snprintf(conn, sizeof(conn), "USB: %s\nRX msgs: %lu\nErrores: %lu\nUltimo dato: %lus",
           usb,
           static_cast<unsigned long>(state.rxMessages),
           static_cast<unsigned long>(state.rxErrors),
           state.lastStatusMs ? static_cast<unsigned long>((millis() - state.lastStatusMs) / 1000UL) : 0UL);
  setLabel(settingsConn_, conn, lastSettingsConn_, sizeof(lastSettingsConn_));

  char agent[96];
  snprintf(agent, sizeof(agent), "Agent: %s\nProto v%u", state.lastAgentVersion[0] ? state.lastAgentVersion : "--", static_cast<unsigned>(PULSE_PROTOCOL_VERSION));
  setLabel(settingsAgent_, agent, lastSettingsAgent_, sizeof(lastSettingsAgent_));

  if (settingsBrightSlider_) lv_slider_set_value(settingsBrightSlider_, brightness_, LV_ANIM_OFF);
  if (settingsBrightValue_) { char b[16]; snprintf(b, sizeof(b), "%u%%", static_cast<unsigned>(brightness_)); lv_label_set_text(settingsBrightValue_, b); }
  if (settingsSleepValue_) lv_label_set_text(settingsSleepValue_, sleepLabels_[sleepOpt_]);
  if (settingsInfo_) {
    char touch[96];
    snprintf(touch, sizeof(touch), "RAW %u,%u\nXY %u,%u\nToques %lu",
             Touch::rawX(), Touch::rawY(), Touch::mappedX(), Touch::mappedY(),
             (unsigned long)Touch::taps());
    lv_label_set_text(settingsInfo_, touch);
  }
}

} // namespace

void begin() {
  lv_init();
  Panel::begin();
  Touch::begin();

  lv_disp_draw_buf_init(&drawBuf_, buf1_, nullptr, PULSE_SCREEN_W * 20);
  lv_disp_drv_init(&dispDrv_);
  dispDrv_.hor_res = PULSE_SCREEN_W;
  dispDrv_.ver_res = PULSE_SCREEN_H;
  dispDrv_.flush_cb = dispFlush;
  dispDrv_.draw_buf = &drawBuf_;
  lv_disp_drv_register(&dispDrv_);

  lv_indev_drv_init(&indevDrv_);
  indevDrv_.type = LV_INDEV_TYPE_POINTER;
  indevDrv_.read_cb = touchRead;
  lv_indev_drv_register(&indevDrv_);

  lastActivityMs_ = millis();
  buildUi();
  buildTouchDiagnostic();
  Panel::setBacklight(brightness_);
}

void tick() {
  lv_timer_handler();
  if (diagnostic_) {
    char text[100];
    snprintf(text, sizeof(text), "RAW %u,%u  XY %u,%u\nToques %lu  LVGL %lu",
             Touch::rawX(), Touch::rawY(), Touch::mappedX(), Touch::mappedY(),
             (unsigned long)Touch::taps(), (unsigned long)buttonEvents_);
    static char previous[100] = "";
    setLabel(diagnosticText_, text, previous, sizeof(previous));
    if (Touch::pressed()) {
      lv_obj_set_pos(diagnosticMarker_, (int)Touch::mappedX() - 6, (int)Touch::mappedY() - 6);
      lv_obj_clear_flag(diagnosticMarker_, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(diagnosticMarker_, LV_OBJ_FLAG_HIDDEN);
  }
  if (toastUntilMs_ && millis() > toastUntilMs_) {
    toastUntilMs_ = 0;
    if (appsToast_) lv_obj_add_flag(appsToast_, LV_OBJ_FLAG_HIDDEN);
  }
  // Automatic sleep deliberately disabled during physical diagnostics.
}

void setBrightness(uint8_t percent) {
  if (percent < PULSE_BRIGHTNESS_MIN) percent = PULSE_BRIGHTNESS_MIN;
  if (percent > 100) percent = 100;
  brightness_ = percent;
  Panel::setBacklight(brightness_);
}

uint8_t brightness() { return brightness_; }

void setSleepOption(uint8_t index) {
  if (index >= PULSE_SLEEP_OPTION_COUNT) index = 0;
  sleepOpt_ = index;
}
uint8_t sleepOptionIndex() { return sleepOpt_; }
uint32_t sleepTimeoutMs() { return PULSE_SLEEP_OPTIONS_MS[sleepOpt_]; }
void onUserActivity() {
  lastActivityMs_ = millis();
  if (sleeping_) wake();
}
bool isSleeping() { return sleeping_; }
void wake() {
  sleeping_ = false;
  Panel::setSleeping(false);
  lastActivityMs_ = millis();
  dirty_ = true;
}
void sleep() {
  // Disabled until display stability is confirmed.
}
void markDirty() { dirty_ = true; }
void setTouchDiagnostic(bool enabled) {
  diagnostic_ = enabled;
  if (enabled) {
    lv_obj_clear_flag(diagnosticScreen_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(diagnosticScreen_);
  } else {
    lv_obj_add_flag(diagnosticScreen_, LV_OBJ_FLAG_HIDDEN);
    dirty_ = true;
  }
}
bool touchDiagnostic() { return diagnostic_; }
uint32_t inputReads() { return inputReads_; }
uint32_t inputPresses() { return inputPresses_; }
uint32_t inputReleases() { return inputReleases_; }
uint32_t buttonEvents() { return buttonEvents_; }

void update(const DeckState& state, const PulseClock& clock, bool force) {
  if (sleeping_) return; // don't churn UI while display is off
  if (!dirty_ && !force) {
    // still refresh clock/top status periodically (cheap labels)
  }
  updateTopBar(state, clock);
  if (current_ == SCR_HOME || dirty_ || force) updateHome(state, clock);
  if (current_ == SCR_MONITOR || dirty_ || force) updateCodex(state), updateOpenCode(state);
  if (current_ == SCR_SETTINGS || dirty_ || force) updateSettings(state);
  dirty_ = false;
}

}  // namespace PulseUi
