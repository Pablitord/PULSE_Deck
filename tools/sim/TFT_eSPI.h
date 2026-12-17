#pragma once
#include <stdint.h>
class TFT_eSPI {
public:
  void startWrite() {}
  void setAddrWindow(int x, int y, int w, int h);
  void pushColors(uint16_t* pixels, int count, bool swap);
  void endWrite() {}
};
