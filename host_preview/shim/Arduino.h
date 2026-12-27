// Just enough of Arduino to build Adafruit_GFX and ui.h on a Pi.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
typedef bool boolean;
#define PROGMEM
#define pgm_read_byte(a) (*(const uint8_t *)(a))
#define pgm_read_word(a) (*(const uint16_t *)(a))
#define pgm_read_dword(a) (*(const uint32_t *)(a))
#define F(s) (s)
#define radians(d) ((d) * 0.017453292519943295)
class __FlashStringHelper;
struct String : std::string { using std::string::string; };
template <class T> T min(T a, T b) { return a < b ? a : b; }
template <class T> T max(T a, T b) { return a > b ? a : b; }
#include "Print.h"
