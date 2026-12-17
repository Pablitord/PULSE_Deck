#pragma once
#include <stdint.h>

struct DeckApp {
  const char* id;
  const char* label;
  const uint8_t* pixels;
};
constexpr int kAppCount = 24;
constexpr int kIconSize = 46;
extern const DeckApp deckApps[];
