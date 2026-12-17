#pragma once
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

extern uint32_t simMillis;
static inline uint32_t millis(void) { return simMillis; }

#ifdef __cplusplus
#include <string>
struct SimSerial {
  std::string input, output;
  void setRxBufferSize(int) {}
  void begin(int) {}
  bool available() { return !input.empty(); }
  int read() { int c = input[0]; input.erase(0, 1); return c; }
  size_t write(uint8_t c) { output += char(c); return 1; }
  size_t write(const uint8_t* data, size_t size) {
    output.append(reinterpret_cast<const char*>(data), size);
    return size;
  }
  void println() { output += '\n'; }
  template <typename... Args> void printf(const char* fmt, Args... args) {
    char line[512];
    snprintf(line, sizeof(line), fmt, args...);
    output += line;
  }
};
extern SimSerial Serial;
#endif
