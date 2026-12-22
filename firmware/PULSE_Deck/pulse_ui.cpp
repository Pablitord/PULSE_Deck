#include "pulse_ui.h"
#include "deck_icons.h"
#include "pulse_panel.h"
#include "pulse_protocol.h"
#include "pulse_touch.h"
#include <initializer_list>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(deckFont12)
LV_FONT_DECLARE(deckFont16)

namespace PulseUi {
namespace {
constexpr uint32_t BG = 0x080B15, RAIL = 0x111624, CARD = 0x171E30;
constexpr uint32_t TEXT = 0xF5F7FF, SECONDARY = 0xB0BDD5, MUTED = 0x8292AD;
constexpr uint32_t SKY = 0x63CFFF, LILAC = 0xB59AFF, MINT = 0x58E8BC, WARN = 0xFFBB73;
constexpr int RAIL_W = 52, WIDTH = 320 - RAIL_W, PER_PAGE = 12;
constexpr int PAGES = kAppCount / PER_PAGE;
static_assert(kAppCount == 2 * PER_PAGE && LV_COLOR_DEPTH == 16 && !LV_COLOR_16_SWAP);
enum View { APPS, LIMITS, AI, STATUS, VIEW_COUNT };
DisplaySettings prefs;
const char* profiles[] = {"Trabajo", "Silencioso", "Diagnóstico"};
const char* accents[] = {"Azul", "Violeta", "Turquesa", "Coral"};
uint32_t editUntil = 0;
bool firstSettings = true, rebuild = false, infoOpen = false;
bool working[2] = {};
lv_obj_t *controls, *infoPage, *brightness, *brightnessBar, *themeName, *accentName, *profileName;
lv_obj_t *homeTime, *homeDate, *homeProfile, *homeLine[2], *homeElapsed[2], *homeIcon[2], *homeDot[2];
lv_obj_t *homeQuota[2], *homeBars[2], *homeRecent;
TaskPhase previousPhase[2] = {}, lastPhase = TaskPhase::Unknown;
int lastProvider = -1;
char lastTime[8] = {}, localTime[8] = "--:--";

lv_disp_draw_buf_t drawBuf;
lv_color_t pixels[PULSE_SCREEN_W * 20];
lv_disp_drv_t display;
lv_indev_drv_t pointer;
lv_obj_t *views[VIEW_COUNT], *nav[VIEW_COUNT], *navText[VIEW_COUNT], *navGlyph[VIEW_COUNT];
lv_obj_t *clockText, *brand, *linkText, *linkDot, *dots[PAGES], *feedback;
lv_obj_t *icons[PER_PAGE], *names[PER_PAGE];
lv_img_dsc_t images[kAppCount];
lv_obj_t *summary, *plan, *limitStatus, *model, *provider, *session, *tokenText, *contextBar, *contextStatus;
lv_obj_t *statusRows[5];
lv_obj_t *aiSummary, *contextDetail;
lv_obj_t *banner, *bannerTitle, *bannerText, *bannerMark, *deskHint, *aiDot;
const char* providers[] = {"OpenCode", "Codex"};
uint32_t seen[2] = {}, bannerUntil = 0;
int bannerSource = -1;
TaskPhase shownPhase = TaskPhase::Unknown;
bool contextOpen = false;
lv_obj_t *diagnosticScreen, *marker, *diagnosticText;
struct LimitWidgets { lv_obj_t *remaining, *caption, *used, *ring, *reset; };
LimitWidgets limits[2];
lv_obj_t *history, *historyTitle, *historyReset, *bars[7], *peaks[7], *days[7];
lv_obj_t *desk, *deskTime, *deskDate, *deskLink, *deskFree[2], *deskBars[2];
const char* weekdays[] = {"Lunes", "Martes", "Miércoles", "Jueves", "Viernes", "Sábado", "Domingo"};
const char* months[] = {"ene","feb","mar","abr","may","jun","jul","ago","sep","oct","nov","dic"};
int detail = -1;
bool deskActive = false, clockReady = false;
uint32_t lastInput = 0;

View current = AI;
int page = 0;
bool dirty = true, diagnostic = false, pressed = false, dragged = false;
bool online = false, launchEnabled = false;
int startX, startY, swipe = 0;
uint32_t reads = 0, presses = 0, releases = 0, clicks = 0;
uint32_t pending = 0, sentAt = 0, feedbackUntil = 0;
const char* pendingLabel = nullptr;

lv_color_t col(uint32_t color) {
  static const uint32_t accent[2][4] = {
    {SKY, 0xCAAAFF, 0x43DED5, 0xFF9986}, {0x0064AA, 0x7536BC, 0x00736B, 0xB13D23}
  };
  if (color == SKY) return lv_color_hex(accent[prefs.light][prefs.accent]);
  if (color == LILAC && prefs.accent == 1) return lv_color_hex(accent[prefs.light][0]);
  if (prefs.light) {
    switch (color) {
      case BG: color = 0xEDF2F9; break;
      case RAIL: color = 0xE0E8F3; break;
      case CARD: color = 0xFFFFFF; break;
      case TEXT: color = 0x102038; break;
      case SECONDARY: color = 0x3B526E; break;
      case MUTED: color = 0x526684; break;
      case LILAC: color = 0x6844BE; break;
      case MINT: color = 0x00724F; break;
      case WARN: color = 0x9E5000; break;
      case 0xFF647A: color = 0xB51D43; break;
      case 0x203754: case 0x202C44: color = 0xD1E4FC; break;
      case 0x2A4169: color = 0xB5CDF0; break;
      case 0x30394C: case 0x303B54: color = 0xD6E0ED; break;
    }
  }
  return lv_color_hex(color);
}

void visible(lv_obj_t* obj, bool show) {
  if (show) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

void text(lv_obj_t* obj, const char* value) {
  if (strcmp(lv_label_get_text(obj), value)) lv_label_set_text(obj, value);
}

void tint(lv_obj_t* obj, uint32_t color) {
  if (lv_obj_get_style_text_color(obj, LV_PART_MAIN).full != col(color).full)
    lv_obj_set_style_text_color(obj, col(color), 0);
}

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, uint32_t color, int radius = 0) {
  lv_obj_t* obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_size(obj, w, h);
  lv_obj_set_style_bg_color(obj, col(color), 0);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(obj, radius, 0);
  return obj;
}

lv_obj_t* label(lv_obj_t* parent, int x, int y, int width, const lv_font_t* font,
                uint32_t color, const char* value, lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  lv_obj_t* obj = lv_label_create(parent);
  if (font == &lv_font_montserrat_12) font = &deckFont12;
  if (font == &lv_font_montserrat_16) font = &deckFont16;
  lv_obj_set_style_text_font(obj, font, 0);
  lv_obj_set_style_text_color(obj, col(color), 0);
  lv_obj_set_style_text_align(obj, align, 0);
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_size(obj, width, font->line_height);
  lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
  lv_label_set_text(obj, value);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  return obj;
}

lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, lv_event_cb_t cb, int index) {
  lv_obj_t* obj = box(parent, x, y, w, h, CARD, 10);
  lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_color(obj, col(0x2A4169), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
  lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(index)));
  return obj;
}

int indexOf(lv_event_t* e) { return int(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))); }

lv_obj_t* progress(lv_obj_t* parent, int x, int y, int w, uint32_t color) {
  lv_obj_t* obj = lv_bar_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_size(obj, w, 8);
  lv_obj_set_style_bg_color(obj, col(0x30394C), 0);
  lv_obj_set_style_bg_color(obj, col(color), LV_PART_INDICATOR);
  for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
    lv_obj_set_style_radius(obj, 4, part);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, part);
  }
  return obj;
}

void setPage(int next) {
  page = (next + PAGES) % PAGES;
  for (int i = 0; i < PER_PAGE; ++i) {
    const int id = page * PER_PAGE + i;
    lv_img_set_src(icons[i], &images[id]);
    text(names[i], deckApps[id].label);
  }
  for (int i = 0; i < PAGES; ++i) {
    const int w = i == page ? 15 : 5;
    lv_obj_set_width(dots[i], w);
    lv_obj_set_x(dots[i], i == 0 ? WIDTH/2 - 3 - w : WIDTH/2 + 3);
    lv_obj_set_style_bg_color(dots[i], col(i == page ? SKY : 0x45516B), 0);
  }
}

bool showingSummary() { return current == AI && !contextOpen; }

void setContext(bool open) {
  contextOpen = open;
  visible(aiSummary, !open);
  visible(contextDetail, open);
  visible(clockText, !showingSummary());
  visible(brand, showingSummary());
  dirty = true;
}

void show(View view) {
  current = view;
  infoOpen = false;
  visible(infoPage, false);
  visible(controls, true);
  setContext(false);
  detail = -1;
  visible(summary, true);
  visible(history, false);
  for (int i = 0; i < VIEW_COUNT; ++i) {
    bool active = (i == current);
    visible(views[i], active);
    lv_obj_set_style_bg_opa(nav[i], active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(nav[i], col(0x203754), 0);
    tint(navText[i], active ? TEXT : SECONDARY);
    tint(navGlyph[i], active ? SKY : MUTED);
  }
  dirty = true;
}

void navigate(lv_event_t* e) {
  if (dragged) return;
  ++clicks;
  View view = static_cast<View>(indexOf(e));
  if (view == APPS && current == APPS) setPage(page + 1);
  else show(view);
}

void notify(const char* message, uint32_t color, uint32_t duration) {
  text(feedback, message);
  tint(feedback, color);
  visible(feedback, true);
  feedbackUntil = millis() + duration;
}

void launch(lv_event_t* e) {
  if (dragged || diagnostic || pending) return;
  ++clicks;
  if (!online || !launchEnabled) {
    notify(online ? "Actualiza el agente" : "Conecta el agente por USB", WARN, 1800);
    return;
  }
  if (sentAt && millis() - sentAt < 500) return;
  const DeckApp& app = deckApps[page * PER_PAGE + indexOf(e)];
  sentAt = millis();
  pending = sentAt ? sentAt : 1;
  pendingLabel = app.label;
  char msg[56];
  snprintf(msg, sizeof(msg), "Abriendo %s...", app.label);
  notify(msg, SKY, 4000);
  PulseSerialProtocol::sendLaunch(app.id, pending);
}

void buildApps(lv_obj_t* root) {
  for (int i = 0; i < kAppCount; ++i) {
    images[i].header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    images[i].header.w = images[i].header.h = kIconSize;
    images[i].data_size = kIconSize * kIconSize * 3;
    images[i].data = deckApps[i].pixels;
  }
  for (int i = 0; i < PER_PAGE; ++i) {
    auto tile = button(root, 2 + i % 4 * 66, 4 + i / 4 * 73, 66, 72, launch, i);
    icons[i] = lv_img_create(tile);
    lv_obj_clear_flag(icons[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(icons[i], (66 - kIconSize) / 2, 4);
    names[i] = label(tile, 0, 53, 66, &lv_font_montserrat_12, TEXT, "", LV_TEXT_ALIGN_CENTER);
  }
  for (auto& dot : dots) dot = box(root, 0, 229, 5, 5, MUTED, 3);
  feedback = label(root, 0, 222, WIDTH, &lv_font_montserrat_12, SKY, "", LV_TEXT_ALIGN_CENTER);
  lv_obj_set_style_bg_color(feedback, col(BG), 0);
  lv_obj_set_style_bg_opa(feedback, LV_OPA_COVER, 0);
  visible(feedback, false);
  setPage(0);
}

void buildRail(lv_obj_t* root) {
  auto rail = box(root, 0, 0, RAIL_W, 240, RAIL);
  clockText = label(rail, 0, 7, RAIL_W, &lv_font_montserrat_14, TEXT, "--:--", LV_TEXT_ALIGN_CENTER);
  brand = label(rail, 0, 8, RAIL_W, &lv_font_montserrat_12, SKY, "PULSE", LV_TEXT_ALIGN_CENTER);
  linkDot = box(rail, 9, 30, 6, 6, WARN, 3);
  linkText = label(rail, 19, 27, 32, &lv_font_montserrat_10, SECONDARY, "USB");
  const char* title[] = {"Apps", "Codex", "IA", "Deck"};
  const char* glyph[] = {LV_SYMBOL_HOME, LV_SYMBOL_CHARGE, LV_SYMBOL_LIST, LV_SYMBOL_SETTINGS};
  for (int i = 0; i < VIEW_COUNT; ++i) {
    nav[i] = button(rail, 3, 45 + 48*i, 46, 46, navigate, i);
    navGlyph[i] = label(nav[i], 0, 4, 46, &lv_font_montserrat_20, MUTED, glyph[i], LV_TEXT_ALIGN_CENTER);
    navText[i] = label(nav[i], 0, 30, 46, &lv_font_montserrat_10, SECONDARY, title[i], LV_TEXT_ALIGN_CENTER);
  }
  aiDot = box(nav[AI], 36, 4, 7, 7, SKY, 4);
  visible(aiDot, false);
}

void inspectLimit(lv_event_t* e) {
  if (dragged) return;
  ++clicks;
  detail = indexOf(e);
  visible(summary, detail < 0);
  visible(history, detail >= 0);
  dirty = true;
}

void buildLimits(lv_obj_t* root) {
  summary = box(root, 0, 0, WIDTH, 216, BG);
  label(summary, 12, 5, 80, &lv_font_montserrat_20, TEXT, "Codex");
  auto badge = box(summary, 85, 7, 62, 20, 0x203754, 6);
  plan = label(badge, 0, 3, 62, &lv_font_montserrat_10, SKY, "", LV_TEXT_ALIGN_CENTER);
  label(summary, 151, 10, 106, &lv_font_montserrat_12, SECONDARY, "Ver historial " LV_SYMBOL_RIGHT, LV_TEXT_ALIGN_RIGHT);
  for (int i = 0; i < 2; ++i) {
    auto card = button(summary, 9, 35 + i*92, 250, 85, inspectLimit, i);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    auto& row = limits[i];
    uint32_t accent = i == 0 ? SKY : LILAC;
    row.ring = lv_arc_create(card);
    lv_obj_remove_style_all(row.ring);
    lv_obj_clear_flag(row.ring, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(row.ring, 9, 8);
    lv_obj_set_size(row.ring, 68, 68);
    lv_arc_set_rotation(row.ring, 270);
    lv_arc_set_bg_angles(row.ring, 0, 360);
    lv_arc_set_value(row.ring, 0);
    for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
      lv_obj_set_style_arc_width(row.ring, 5, part);
      lv_obj_set_style_arc_rounded(row.ring, true, part);
      lv_obj_set_style_arc_color(row.ring, col(part == LV_PART_MAIN ? 0x303B54 : accent), part);
    }
    row.remaining = label(card, 9, 22, 68, &lv_font_montserrat_20, TEXT, "", LV_TEXT_ALIGN_CENTER);
    row.caption = label(card, 9, 47, 68, &lv_font_montserrat_12, accent, "libre", LV_TEXT_ALIGN_CENTER);
    label(card, 88, 10, 146, &lv_font_montserrat_16, TEXT, i ? "Semanal" : "5 horas");
    row.used = label(card, 88, 33, 156, &lv_font_montserrat_14, SECONDARY, "");
    row.reset = label(card, 88, 57, 156, &lv_font_montserrat_12, accent, "");
  }
  auto shortcut = button(summary, 151, 0, 115, 34, inspectLimit, 0);
  lv_obj_set_style_bg_opa(shortcut, LV_OPA_TRANSP, LV_STATE_PRESSED);
  history = box(root, 0, 0, WIDTH, 216, BG);
  auto back = button(history, 4, 0, 260, 38, inspectLimit, -1);
  label(back, 8, 9, 20, &lv_font_montserrat_16, SKY, LV_SYMBOL_LEFT);
  historyTitle = label(back, 30, 9, 224, &lv_font_montserrat_16, TEXT, "");
  auto chart = box(history, 9, 39, 250, 142, CARD, 12);
  label(chart, 10, 8, 230, &lv_font_montserrat_12, SECONDARY, "Máximo usado por día", LV_TEXT_ALIGN_CENTER);
  for (int i = 0; i < 7; ++i) {
    int x = 6 + 34*i;
    bars[i] = box(chart, x+8, 112, 18, 2, SKY, 4);
    peaks[i] = label(chart, x, 94, 34, &lv_font_montserrat_10, TEXT, "", LV_TEXT_ALIGN_CENTER);
    days[i] = label(chart, x, 119, 34, &lv_font_montserrat_12, i==6 ? TEXT : SECONDARY, "", LV_TEXT_ALIGN_CENTER);
  }
  historyReset = label(history, 4, 191, 260, &lv_font_montserrat_12, TEXT, "", LV_TEXT_ALIGN_CENTER);
  limitStatus = label(root, 12, 219, 244, &lv_font_montserrat_12, SECONDARY, "", LV_TEXT_ALIGN_CENTER);
}

void toggleContext(lv_event_t*) {
  if (dragged) return;
  ++clicks;
  setContext(!contextOpen);
}

void buildContext(lv_obj_t* parent) {
  contextDetail = box(parent, 0, 0, WIDTH, 240, BG);
  auto root = contextDetail;
  auto back = button(root, 0, 0, WIDTH, 37, toggleContext, 0);
  label(back, 12, 9, 244, &lv_font_montserrat_16, TEXT, LV_SYMBOL_LEFT "  OpenCode");
  auto card = box(root, 10, 38, 248, 176, CARD, 12);
  model = label(card, 12, 12, 224, &lv_font_montserrat_16, TEXT, "");
  provider = label(card, 12, 38, 224, &lv_font_montserrat_12, SKY, "");
  session = label(card, 12, 59, 224, &lv_font_montserrat_12, SECONDARY, "");
  label(card, 12, 90, 224, &lv_font_montserrat_12, SECONDARY, "Contexto estimado");
  tokenText = label(card, 12, 112, 224, &lv_font_montserrat_12, TEXT, "");
  contextBar = progress(card, 12, 143, 224, MINT);
  contextStatus = label(root, 12, 219, 244, &lv_font_montserrat_12, SECONDARY, "", LV_TEXT_ALIGN_CENTER);
}

void setDesk(bool enabled) {
  deskActive = enabled;
  visible(desk, enabled);
  lastInput = millis();
  dirty = true;
}

void buildDesk(lv_obj_t* root) {
  desk = box(root, 0, 0, 320, 240, BG);
  lv_obj_add_flag(desk, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
  lv_obj_add_event_cb(desk, [](lv_event_t*) { setDesk(false); }, LV_EVENT_CLICKED, nullptr);
  deskLink = label(desk, 0, 13, 320, &lv_font_montserrat_12, MINT, "", LV_TEXT_ALIGN_CENTER);
  deskTime = label(desk, 0, 39, 320, &lv_font_montserrat_48, TEXT, "--:--", LV_TEXT_ALIGN_CENTER);
  deskDate = label(desk, 0, 102, 320, &lv_font_montserrat_16, SECONDARY, "", LV_TEXT_ALIGN_CENTER);
  for (int i = 0; i < 2; ++i) {
    auto card = box(desk, 13 + i*151, 139, 143, 62, CARD, 12);
    label(card, 9, 12, 69, &lv_font_montserrat_12, SECONDARY, i ? "Semanal" : "5 horas");
    deskFree[i] = label(card, 75, 9, 59, &lv_font_montserrat_16, TEXT, "", LV_TEXT_ALIGN_RIGHT);
    deskBars[i] = progress(card, 10, 39, 123, i ? LILAC : SKY);
  }
  deskHint = label(desk, 0, 213, 320, &lv_font_montserrat_12, MUTED, "Toca para volver", LV_TEXT_ALIGN_CENTER);
  setDesk(false);
}

void buildSummary(lv_obj_t* parent) {
  aiSummary = box(parent, 0, 0, WIDTH, 240, BG);
  auto root = aiSummary;
  homeTime = label(root, 11, 6, 108, &lv_font_montserrat_28, TEXT, "--:--");
  homeDate = label(root, 112, 5, 144, &lv_font_montserrat_12, SECONDARY, "", LV_TEXT_ALIGN_RIGHT);
  homeProfile = label(root, 110, 23, 146, &lv_font_montserrat_12, SKY, "", LV_TEXT_ALIGN_RIGHT);
  button(root, 100, 0, 162, 43, navigate, STATUS);
  for (int i=0; i<2; ++i) {
    auto row = button(root, 9, 44+i*55, 250, 49, i ? navigate : toggleContext, LIMITS);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    auto tile = box(row, 8, 8, 33, 33, 0x203754, 10);
    homeIcon[i] = label(tile, 0, 8, 33, &lv_font_montserrat_14, SKY, "", LV_TEXT_ALIGN_CENTER);
    homeDot[i] = box(tile, 12, 12, 9, 9, SKY, 5);
    label(row, 51, 5, 94, &lv_font_montserrat_14, TEXT, providers[i]);
    homeLine[i] = label(row, 51, 26, 188, &lv_font_montserrat_12, MUTED, "");
    homeElapsed[i] = label(row, 145, 7, 76, &lv_font_montserrat_12, SECONDARY, "", LV_TEXT_ALIGN_RIGHT);
    label(row, 230, 8, 14, &lv_font_montserrat_10, MUTED, LV_SYMBOL_RIGHT);
    auto quota = button(root, 9+128*i, 155, 122, 54, navigate, LIMITS);
    lv_obj_set_style_bg_opa(quota, LV_OPA_COVER, 0);
    label(quota, 9, 9, 56, &lv_font_montserrat_12, SECONDARY, i ? "Semana" : "5 horas");
    homeQuota[i] = label(quota, 64, 7, 50, &lv_font_montserrat_16, TEXT, "", LV_TEXT_ALIGN_RIGHT);
    homeBars[i] = progress(quota, 10, 35, 102, SKY);
  }
  homeRecent = label(root, 6, 217, 256, &lv_font_montserrat_12, SECONDARY, "", LV_TEXT_ALIGN_CENTER);
}

void toggleInfo(lv_event_t*) {
  if (dragged) return;
  ++clicks;
  infoOpen = !infoOpen;
  visible(controls, !infoOpen);
  visible(infoPage, infoOpen);
  dirty = true;
}

void adjust(lv_event_t* e) {
  if (dragged || diagnostic) return;
  ++clicks;
  const int action = indexOf(e);
  const char* key;
  char value[8];
  if (action == 0 || action == 1) {
    int next = prefs.brightness + (action ? 10 : -10);
    if (next < PULSE_BRIGHTNESS_MIN || next > 100) return;
    prefs.brightness = next;
    Panel::setBacklight(next);
    key = "brightness";
    snprintf(value, sizeof(value), "%d", next);
  } else if (action == 2) {
    prefs.light = !prefs.light;
    key = "light";
    strcpy(value, prefs.light ? "true" : "false");
    rebuild = true;
  } else {
    prefs.accent = (prefs.accent+1)%4;
    key = "accent";
    snprintf(value, sizeof(value), "%u", unsigned(prefs.accent));
    rebuild = true;
  }
  if (online && !firstSettings) {
    Serial.printf("{\"v\":1,\"type\":\"display_setting\",\"source\":\"device\","
                  "\"payload\":{\"profile\":%u,\"key\":\"%s\",\"value\":%s}}\n",
                  unsigned(prefs.profile), key, value);
    editUntil = millis()+2500;
  }
  dirty = true;
}

void buildStatus(lv_obj_t* root) {
  controls = box(root, 0, 0, WIDTH, 240, BG);
  profileName = label(controls, 12, 12, 162, &lv_font_montserrat_16, TEXT, "");
  auto info = button(controls, 177, 0, 83, 43, toggleInfo, 0);
  label(info, 0, 14, 77, &lv_font_montserrat_12, SKY, "Equipo " LV_SYMBOL_RIGHT, LV_TEXT_ALIGN_RIGHT);
  auto light = box(controls, 9, 45, 250, 62, CARD, 12);
  for (int i=0; i<2; ++i) {
    auto step = button(light, 4+i*194, 5, 48, 52, adjust, i);
    label(step, 0, 14, 48, &lv_font_montserrat_20, SKY, i ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, LV_TEXT_ALIGN_CENTER);
  }
  brightness = label(light, 52, 9, 146, &lv_font_montserrat_16, TEXT, "", LV_TEXT_ALIGN_CENTER);
  brightnessBar = progress(light, 58, 40, 134, SKY);
  for (int i=0; i<2; ++i) {
    auto choice = button(controls, 9+i*128, 115, 122, 61, adjust, 2+i);
    lv_obj_set_style_bg_opa(choice, LV_OPA_COVER, 0);
    label(choice, 11, 8, 100, &lv_font_montserrat_12, SECONDARY, i ? "Acento" : "Tema");
    auto value = label(choice, 11, 30, 101, &lv_font_montserrat_16, i ? SKY : TEXT, "");
    if (i) accentName = value;
    else themeName = value;
  }
  infoPage = box(root, 0, 0, WIDTH, 180, BG);
  auto back = button(infoPage, 4, 0, 254, 40, toggleInfo, 0);
  label(back, 8, 10, 230, &lv_font_montserrat_16, SKY, LV_SYMBOL_LEFT "  PULSE Deck");
  auto card = box(infoPage, 10, 40, 248, 140, CARD, 12);
  const char* titles[] = {"Agente", "Firmware", "Pantalla", "Táctil", "Brillo"};
  for (int i = 0; i < 5; ++i) {
    label(card, 12, 10 + i*27, 74, &lv_font_montserrat_12, SECONDARY, titles[i]);
    statusRows[i] = label(card, 88, 10 + i*27, 148, &lv_font_montserrat_12, TEXT, "", LV_TEXT_ALIGN_RIGHT);
  }
  text(statusRows[1], PULSE_FW_VERSION);
  text(statusRows[2], "320 x 240");
  auto open = button(root, 10, 186, 248, 45, [](lv_event_t*) {
    if (!dragged) { ++clicks; setDesk(true); }
  }, 0);
  lv_obj_set_style_bg_color(open, col(0x203754), 0);
  lv_obj_set_style_bg_opa(open, LV_OPA_COVER, 0);
  label(open, 0, 14, 248, &lv_font_montserrat_14, SKY, LV_SYMBOL_EYE_OPEN "  Modo escritorio", LV_TEXT_ALIGN_CENTER);
}

void dismiss() {
  bannerSource = -1;
  visible(banner, false);
}

void buildBanner(lv_obj_t* root) {
  banner = button(root, 6, 5, 308, 56, [](lv_event_t*) { dismiss(); }, 0);
  lv_obj_set_style_bg_opa(banner, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(banner, col(0x202C44), 0);
  bannerMark = box(banner, 8, 8, 5, 40, SKY, 3);
  bannerTitle = label(banner, 23, 7, 248, &lv_font_montserrat_12, SECONDARY, "");
  bannerText = label(banner, 23, 27, 248, &lv_font_montserrat_16, TEXT, "");
  label(banner, 276, 19, 24, &lv_font_montserrat_16, SECONDARY, LV_SYMBOL_CLOSE);
  dismiss();
}

void buildDiagnostic(lv_obj_t* root) {
  diagnosticScreen = box(root, 0, 0, 320, 240, BG);
  lv_obj_add_flag(diagnosticScreen, LV_OBJ_FLAG_CLICKABLE);
  const int xy[][2] = {{0,0}, {272,0}, {0,192}, {272,192}, {136,96}};
  for (int i = 0; i < 5; ++i) {
    auto target = button(diagnosticScreen, xy[i][0], xy[i][1], 48, 48,
                         [](lv_event_t*) { ++clicks; }, i);
    lv_obj_set_style_bg_opa(target, LV_OPA_COVER, 0);
    char num[] = {char('1'+i), 0};
    label(target, 0, 12, 48, &lv_font_montserrat_20, SKY, num, LV_TEXT_ALIGN_CENTER);
  }
  diagnosticText = label(diagnosticScreen, 10, 56, 300, &lv_font_montserrat_12, TEXT, "", LV_TEXT_ALIGN_CENTER);
  lv_obj_set_height(diagnosticText, 34);
  marker = box(diagnosticScreen, 0, 0, 12, 12, 0xFF4265, 6);
  visible(diagnosticScreen, false);
}

void flush(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* data) {
  const int w = lv_area_get_width(area), h = lv_area_get_height(area);
  Panel::tft.startWrite();
  Panel::tft.setAddrWindow(area->x1, area->y1, w, h);
  Panel::tft.pushColors(&data->full, w*h, true);
  Panel::tft.endWrite();
  lv_disp_flush_ready(driver);
}

void touchRead(lv_indev_drv_t*, lv_indev_data_t* data) {
  uint16_t x, y;
  bool down = Touch::read(x, y);
  if (down || pressed) lastInput = millis();
  ++reads;
  if (down && !pressed) {
    ++presses;
    startX = x;
    startY = y;
    dragged = false;
  }
  if (pressed) {
    const int dx = int(x) - startX, dy = int(y) - startY;
    if (abs(dx) > 16 || abs(dy) > 16) dragged = true;
    if (!down) {
      ++releases;
      if (!diagnostic && !deskActive && !(bannerSource >= 0 && startY <= 61) &&
          current == APPS && startX >= RAIL_W && abs(dx) >= 42 && abs(dx) > abs(dy))
        swipe = dx < 0 ? 1 : -1;
    }
  }
  pressed = down;
  data->state = down ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
  data->point.x = x;
  data->point.y = y;
}

uint32_t quotaColor(const CodexLimitView& limit, int i) {
  if (!limit.present) return MUTED;
  if (limit.remainingPercent < 10) return 0xFF647A;
  if (limit.remainingPercent < 20) return WARN;
  return i ? LILAC : SKY;
}

void resetText(char* buf, size_t n, const CodexLimitView& limit, bool exact) {
  int year, month, day, hour, minute;
  if (!limit.present) snprintf(buf, n, "Sin datos");
  else if (limit.usedPercent == 0) snprintf(buf, n, "Cuota completa");
  else if (sscanf(limit.resetsAt, "%d-%d-%dT%d:%d", &year, &month, &day, &hour, &minute) != 5 ||
           month < 1 || month > 12) snprintf(buf, n, "Sin fecha");
  else if (exact || limit.resetSeconds < 0)
    snprintf(buf, n, "Renueva: %02d/%02d a las %02d:%02d", day, month, hour, minute);
  else if (!limit.resetSeconds) snprintf(buf, n, "Actualizando...");
  else {
    int mins = (limit.resetSeconds + 59) / 60;
    if (mins >= 1440) snprintf(buf, n, "En %d d %d h  /  %d %s", mins/1440, (mins/60)%24, day, months[month-1]);
    else snprintf(buf, n, "En %d h %02d min  /  %02d:%02d", mins/60, mins%60, hour, minute);
  }
}

void updateLimit(int i, const CodexLimitView& limit, bool stale) {
  auto& row = limits[i];
  char buf[72];
  uint32_t accent = quotaColor(limit, i);
  if (lv_obj_get_style_arc_color(row.ring, LV_PART_INDICATOR).full != col(accent).full)
    lv_obj_set_style_arc_color(row.ring, col(accent), LV_PART_INDICATOR);
  tint(row.caption, accent);
  tint(row.reset, accent);
  if (!limit.present) {
    text(row.remaining, "--");
    text(row.used, "Sin datos");
    text(row.reset, "");
    lv_arc_set_value(row.ring, 0);
    return;
  }
  const int used = int(limit.usedPercent + 0.5f);
  snprintf(buf, sizeof(buf), "%d%%", 100 - used);
  text(row.remaining, buf);
  lv_arc_set_value(row.ring, 100 - used);
  snprintf(buf, sizeof(buf), "%d%% usado", used);
  text(row.used, buf);
  resetText(buf, sizeof(buf), limit, stale);
  text(row.reset, buf);
}

void updateHistory(const DeckState& state) {
  auto& limit = detail ? state.codex.secondary : state.codex.primary;
  const char* shortDays[] = {"Lun","Mar","Mié","Jue","Vie","Sáb","Dom"};
  char buf[64];
  text(historyTitle, detail ? "Historial semanal" : "Historial de 5 horas");
  for (int i = 0; i < 7; ++i) {
    int used = limit.peaks[i];
    if (used >= 0) snprintf(buf, sizeof(buf), "%d%%", used);
    else snprintf(buf, sizeof(buf), "--");
    int height = used > 0 ? 2 + used*64/100 : 2;
    auto color = col(used < 0 ? MUTED : detail ? LILAC : SKY);
    if (lv_obj_get_style_bg_color(bars[i], LV_PART_MAIN).full != color.full ||
        strcmp(lv_label_get_text(peaks[i]), buf)) {
      lv_obj_set_style_bg_color(bars[i], color, 0);
      lv_obj_set_height(bars[i], height);
      lv_obj_set_y(bars[i], 113 - height);
      lv_obj_set_y(peaks[i], 96 - height);
      text(peaks[i], buf);
    }
    text(days[i], i == 6 ? "Hoy" : state.weekday < 0 ? "-" : shortDays[(state.weekday+i+1)%7]);
  }
  resetText(buf, sizeof(buf), limit, true);
  text(historyReset, buf);
}

void updateClockPage(const DeckState& state, const PulseClock& clock) {
  char buf[64];
  text(deskActive ? deskTime : homeTime, localTime);
  if (clock.valid && state.weekday >= 0 && online) {
    snprintf(buf, sizeof(buf), "%s, %d %s", weekdays[state.weekday], clock.day, months[clock.month-1]);
    if (deskActive) {
      size_t len = strlen(buf);
      snprintf(buf+len, sizeof(buf)-len, " %d", clock.year);
    }
  } else snprintf(buf, sizeof(buf), "PULSE Deck");
  text(deskActive ? deskDate : homeDate, buf);
  bool live = online && state.codex.hasData && !state.codex.stale;
  if (deskActive) {
    text(deskLink, !online ? "Sin agente USB" : live ? "Codex  /  Disponible" : "Codex  /  Sin actualizar");
    tint(deskLink, live ? MINT : WARN);
  } else {
    snprintf(buf, sizeof(buf), "%s%s  " LV_SYMBOL_RIGHT, prefs.alerts ? "" : LV_SYMBOL_MUTE "  ", profiles[prefs.profile]);
    text(homeProfile, buf);
  }
  for (int i = 0; i < 2; ++i) {
    auto& limit = i ? state.codex.secondary : state.codex.primary;
    int freePct = limit.present ? 100 - int(limit.usedPercent + 0.5f) : 0;
    if (limit.present) snprintf(buf, sizeof(buf), "%d%%", freePct);
    auto value = deskActive ? deskFree[i] : homeQuota[i];
    auto bar = deskActive ? deskBars[i] : homeBars[i];
    text(value, limit.present ? buf : "--");
    auto accent = live ? quotaColor(limit, i) : MUTED;
    tint(value, accent);
    if (lv_obj_get_style_bg_color(bar, LV_PART_INDICATOR).full != col(accent).full)
      lv_obj_set_style_bg_color(bar, col(accent), LV_PART_INDICATOR);
    lv_bar_set_value(bar, freePct, LV_ANIM_OFF);
  }
}

struct PhaseStyle { const char* title; uint32_t color; int priority; };
PhaseStyle styleFor(TaskPhase phase) {
  switch (phase) {
    case TaskPhase::Idle: return {"En espera", SECONDARY, 0};
    case TaskPhase::Working: return {"Trabajando...", SKY, 1};
    case TaskPhase::Approval: return {"Permiso pendiente", WARN, 6};
    case TaskPhase::Input: return {"Espera tu respuesta", WARN, 5};
    case TaskPhase::Done: return {"Tarea terminada", MINT, 2};
    case TaskPhase::Failed: return {"Error en la tarea", 0xFF647A, 4};
    case TaskPhase::Interrupted: return {"Tarea interrumpida", LILAC, 3};
    default: return {"Sin señal", MUTED, 0};
  }
}

void paint(lv_obj_t* obj, uint32_t color) {
  if (lv_obj_get_style_bg_color(obj, LV_PART_MAIN).full != col(color).full)
    lv_obj_set_style_bg_color(obj, col(color), 0);
}

void updateActivity(const DeckState& state) {
  bool live = online && millis() - state.lastStatusMs < PULSE_STALE_DATA_MS;
  if (bannerSource >= 0 && (!live || !prefs.alerts || diagnostic || state.tasks[bannerSource].phase != shownPhase))
    dismiss();
  const char* glyphs[] = {"?", LV_SYMBOL_PAUSE, LV_SYMBOL_REFRESH, LV_SYMBOL_WARNING,
                          LV_SYMBOL_EDIT, LV_SYMBOL_OK, LV_SYMBOL_CLOSE, LV_SYMBOL_STOP};
  int top = -1, next = -1;
  char buf[72];
  for (int i=0; i<2; ++i) {
    auto& t = state.tasks[i];
    working[i] = live && t.phase == TaskPhase::Working;
    auto style = styleFor(live ? t.phase : TaskPhase::Unknown);
    if (live && t.phase != previousPhase[i]) {
      previousPhase[i] = t.phase;
      if (style.priority && clockReady) {
        lastProvider = i;
        lastPhase = t.phase;
        snprintf(lastTime, sizeof(lastTime), "%s", localTime);
      }
    }
    if (showingSummary() && !deskActive) {
      text(homeLine[i], live ? style.title : "Sin agente USB");
      tint(homeLine[i], style.color);
      visible(homeIcon[i], prefs.symbols);
      visible(homeDot[i], !prefs.symbols);
      if (prefs.symbols) {
        text(homeIcon[i], glyphs[int(live ? t.phase : TaskPhase::Unknown)]);
        tint(homeIcon[i], style.color);
      } else paint(homeDot[i], style.color);
      snprintf(buf, sizeof(buf), "%02lu:%02lu", (unsigned long)(t.elapsed/60), (unsigned long)(t.elapsed%60));
      text(homeElapsed[i], live && style.priority && t.elapsed ? buf : "");
    }
    if (style.priority && (top < 0 || style.priority > styleFor(state.tasks[top].phase).priority)) top = i;
    if (!t.event || seen[i] == t.event) continue;
    if (diagnostic || !prefs.alerts || !live || !style.priority) { seen[i] = t.event; continue; }
    if (next < 0 || style.priority > styleFor(state.tasks[next].phase).priority) next = i;
  }
  visible(aiDot, top >= 0);
  if (top >= 0) paint(aiDot, styleFor(state.tasks[top].phase).color);
  if (showingSummary() && !deskActive) {
    const char* footer = "Cuota libre de Codex";
    if (!live) footer = "Conecta el agente por USB";
    else if (prefs.profile == 2) {
      snprintf(buf, sizeof(buf), "USB  %lu s   /   Errores RX: %lu",
               (unsigned long)((millis()-state.lastStatusMs)/1000U), (unsigned long)state.rxErrors);
      footer = buf;
    } else if (state.codex.stale) footer = "Cuotas sin actualizar";
    else if (lastProvider >= 0) {
      const char* shortState[] = {"", "", "En curso", "Permiso", "Respuesta", "Terminada", "Error", "Interrumpida"};
      snprintf(buf, sizeof(buf), "%s   %s  /  %s", lastTime, providers[lastProvider], shortState[int(lastPhase)]);
      footer = buf;
    }
    text(homeRecent, footer);
  }
  if (deskActive) {
    auto style = styleFor(top < 0 ? TaskPhase::Idle : state.tasks[top].phase);
    if (top >= 0) snprintf(buf, sizeof(buf), "%s  /  %s", providers[top], style.title);
    text(deskHint, top < 0 ? "Toca para volver" : buf);
    tint(deskHint, top < 0 ? MUTED : style.color);
  }
  if (next < 0 || pressed) return;
  auto& task = state.tasks[next];
  auto style = styleFor(task.phase);
  if (bannerSource >= 0 && style.priority <= styleFor(shownPhase).priority) return;
  seen[next] = task.event;
  bannerSource = next;
  shownPhase = task.phase;
  bannerUntil = millis() + (task.phase == TaskPhase::Working ? 3000 : prefs.banner*1000U);
  text(bannerTitle, providers[next]);
  text(bannerText, style.title);
  paint(bannerMark, style.color);
  tint(bannerText, style.color);
  visible(banner, true);
}

void updateContext(const OpenCodeView& oc) {
  const auto& ctx = oc.context;
  char buf[100];
  text(model, !oc.hasData ? "Sin modelo" : oc.model.name[0] ? oc.model.name : oc.model.id);
  snprintf(buf, sizeof(buf), "%s%s%s", oc.model.provider, oc.model.variant[0] ? " / " : "", oc.model.variant);
  text(provider, oc.hasData ? buf : "");
  text(session, oc.hasData ? oc.sessionTitle : "");
  bool valid = oc.hasData && ctx.present && ctx.maxTokens > 0 && ctx.usedTokens >= 0 && ctx.usedPercent >= 0;
  snprintf(buf, sizeof(buf), "%ld / %ld  (%.1f%%)", long(ctx.usedTokens), long(ctx.maxTokens), ctx.usedPercent);
  text(tokenText, valid ? buf : "Sin datos");
  lv_bar_set_value(contextBar, valid ? int(ctx.usedPercent + .5f) : 0, LV_ANIM_OFF);
  text(contextStatus, !online ? "Sin agente USB" : oc.stale ? "Datos desactualizados" : oc.status);
}
// Rebuild only on palette changes, outside input callbacks. Preserve the
// current page, nested view, idle timer and notification deduplication.
void buildScreen() {
  int oldPage = page, oldDetail = detail, source = bannerSource;
  bool wasDesk = deskActive, wasInfo = infoOpen, wasContext = contextOpen;
  uint32_t input = lastInput;
  auto root = lv_scr_act();
  lv_obj_clean(root);
  lv_obj_remove_style_all(root);
  lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(root, col(BG), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  for (auto& view : views) view = box(root, RAIL_W, 0, WIDTH, 240, BG);
  buildRail(root);
  buildApps(views[APPS]);
  buildLimits(views[LIMITS]);
  buildSummary(views[AI]);
  buildContext(views[AI]);
  buildStatus(views[STATUS]);
  buildDesk(root);
  buildBanner(root);
  buildDiagnostic(root);
  show(current);
  setPage(oldPage);
  if (oldDetail >= 0) {
    detail = oldDetail;
    visible(summary, false);
    visible(history, true);
  }
  if (wasContext) setContext(true);
  if (wasInfo) {
    infoOpen = true;
    visible(controls, false);
    visible(infoPage, true);
  }
  if (wasDesk) setDesk(true);
  if (source >= 0) {
    bannerSource = source;
    auto style = styleFor(shownPhase);
    text(bannerTitle, providers[source]);
    text(bannerText, style.title);
    paint(bannerMark, style.color);
    tint(bannerText, style.color);
    visible(banner, true);
  }
  visible(diagnosticScreen, diagnostic);
  lastInput = input;
  rebuild = false;
}

void applySettings(const DeckState& state) {
  if (pressed) return;
  if (state.hasSettings && online && millis()-state.lastStatusMs < PULSE_STALE_DATA_MS &&
      (!editUntil || int32_t(millis()-editUntil) >= 0)) {
    editUntil = 0;
    const auto& s = state.settings;
    if (firstSettings && !presses && !s.home) show(APPS);
    firstSettings = false;
    if (s.brightness != prefs.brightness) Panel::setBacklight(s.brightness);
    if (s.light != prefs.light || s.accent != prefs.accent) rebuild = true;
    if (s.idle != prefs.idle) lastInput = millis();
    prefs = s;
  }
  if (rebuild) buildScreen();
}

void pulseIcons() {
  static uint32_t lastFrame;
  if (millis()-lastFrame < 100 || deskActive || diagnostic || !showingSummary()) return;
  lastFrame = millis();
  int step = abs(int((lastFrame/100)%16)-8);
  for (int i=0; i<2; ++i) {
    lv_opa_t opacity = prefs.motion && working[i] ? 135 + step*15 : LV_OPA_COVER;
    auto icon = prefs.symbols ? homeIcon[i] : homeDot[i];
    if (lv_obj_get_style_opa(icon, LV_PART_MAIN) != opacity)
      lv_obj_set_style_opa(icon, opacity, 0);
  }
}
} // namespace

void begin() {
  lv_init();
  Panel::begin();
  Touch::begin();
  lv_disp_draw_buf_init(&drawBuf, pixels, nullptr, PULSE_SCREEN_W * 20);
  lv_disp_drv_init(&display);
  display.hor_res = PULSE_SCREEN_W;
  display.ver_res = PULSE_SCREEN_H;
  display.flush_cb = flush;
  display.draw_buf = &drawBuf;
  lv_disp_drv_register(&display);
  lv_indev_drv_init(&pointer);
  pointer.type = LV_INDEV_TYPE_POINTER;
  pointer.read_cb = touchRead;
  lv_indev_drv_register(&pointer);
  buildScreen();
}

void tick() {
  pulseIcons();
  lv_timer_handler();
  if (bannerSource >= 0 && int32_t(millis() - bannerUntil) >= 0 && !pressed) dismiss();
  if (!diagnostic && !deskActive && clockReady && !pressed && prefs.idle && millis() - lastInput >= prefs.idle*60000U)
    setDesk(true);
  if (swipe) {
    setPage(page + swipe);
    swipe = 0;
  }
  if (diagnostic) {
    char buf[96];
    snprintf(buf, sizeof(buf), "RAW %u,%u   XY %u,%u\nToques %lu   LVGL %lu",
             Touch::rawX(), Touch::rawY(), Touch::mappedX(), Touch::mappedY(),
             (unsigned long)Touch::taps(), (unsigned long)clicks);
    text(diagnosticText, buf);
    if (Touch::pressed()) lv_obj_set_pos(marker, int(Touch::mappedX())-6, int(Touch::mappedY())-6);
    visible(marker, Touch::pressed());
  }
  if (pending && millis() - sentAt >= 4000) {
    pending = 0;
    notify("Sin respuesta de Windows", WARN, 1800);
  } else if (feedbackUntil && int32_t(millis() - feedbackUntil) >= 0) {
    visible(feedback, false);
    feedbackUntil = 0;
  }
}

void launchResult(uint32_t request, const char* result) {
  if (!pending || request != pending) return;
  pending = 0;
  const bool ok = !strcmp(result, "accepted");
  char msg[64];
  snprintf(msg, sizeof(msg), "%s: %s", pendingLabel,
           ok ? "enviado a Windows" : !strcmp(result, "busy") ? "intenta de nuevo" : "no disponible");
  notify(msg, ok ? MINT : WARN, 1500);
}

void markDirty() { dirty = true; }
bool needsUpdate() { return dirty; }
void setTouchDiagnostic(bool enabled) {
  if (enabled) { setDesk(false); dismiss(); }
  lastInput = millis();
  diagnostic = enabled;
  visible(diagnosticScreen, enabled);
  dirty = true;
}
bool touchDiagnostic() { return diagnostic; }
uint32_t inputReads() { return reads; }
uint32_t inputPresses() { return presses; }
uint32_t inputReleases() { return releases; }
uint32_t buttonEvents() { return clicks; }

void update(const DeckState& state, const PulseClock& clock, bool force) {
  char buf[80];
  online = state.agentOnline;
  clockReady = clock.valid;
  applySettings(state);
  launchEnabled = state.launcher && millis() - state.lastStatusMs < PULSE_STALE_DATA_MS;
  if (clock.valid) {
    uint32_t seconds = clock.hour*3600U + clock.minute*60U + clock.second + (millis() - clock.syncedMillis)/1000U;
    snprintf(localTime, sizeof(localTime), "%02u:%02u", unsigned(seconds / 3600 % 24), unsigned(seconds / 60 % 60));
    if (!showingSummary()) text(clockText, localTime);
  }
  uint32_t led = online ? MINT : WARN;
  if (lv_obj_get_style_bg_color(linkDot, LV_PART_MAIN).full != col(led).full)
    lv_obj_set_style_bg_color(linkDot, col(led), 0);
  text(linkText, online ? "USB" : "OFF");
  updateActivity(state);
  if (deskActive || showingSummary()) updateClockPage(state, clock);
  else if (current == LIMITS) {
    const auto& codex = state.codex;
    if (detail >= 0) updateHistory(state);
    else {
      snprintf(buf, sizeof(buf), "%s", codex.plan[0] ? codex.plan : "--");
      for (char* p = buf; *p; ++p) *p = toupper((unsigned char)*p);
      text(plan, buf);
      updateLimit(0, codex.primary, !online || codex.stale);
      updateLimit(1, codex.secondary, !online || codex.stale);
    }
    if (!online) text(limitStatus, "Sin agente USB");
    else if (!codex.hasData) text(limitStatus, "Sin datos de Codex");
    else if (codex.stale) text(limitStatus, "Datos desactualizados");
    else {
      int h, m;
      if (sscanf(codex.updatedAt, "%*d-%*d-%*dT%d:%d", &h, &m) == 2)
        snprintf(buf, sizeof(buf), "Actualizado a las %02d:%02d", h, m);
      else snprintf(buf, sizeof(buf), "Datos de Codex");
      text(limitStatus, buf);
    }
    tint(limitStatus, !online || codex.stale || !codex.hasData ? WARN : SECONDARY);
  } else if (current == AI && contextOpen) updateContext(state.opencode);
  else if (current == STATUS) {
    text(profileName, profiles[prefs.profile]);
    snprintf(buf, sizeof(buf), "Brillo   %u%%", unsigned(prefs.brightness));
    text(brightness, buf);
    lv_bar_set_value(brightnessBar, prefs.brightness, LV_ANIM_OFF);
    text(themeName, prefs.light ? "Claro" : "Oscuro");
    text(accentName, accents[prefs.accent]);
    snprintf(buf, sizeof(buf), "%u%%", unsigned(prefs.brightness));
    text(statusRows[4], buf);
    snprintf(buf, sizeof(buf), "USB  /  %s", state.lastAgentVersion);
    text(statusRows[0], online ? buf : "Desconectado");
    snprintf(buf, sizeof(buf), "%lu toques", (unsigned long)Touch::taps());
    text(statusRows[3], Touch::present() ? buf : "Sin conexión");
  }
  dirty = false;
}
} // namespace PulseUi
