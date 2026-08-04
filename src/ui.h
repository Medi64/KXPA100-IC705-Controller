#ifndef UI_H
#define UI_H

#include <M5Unified.h>

// UI-related size constants (shared with main and UI)
static constexpr size_t BAND_NAME_LEN = 16;
static constexpr size_t VALUE_LEN = 8;
static constexpr size_t ANTENNA_LEN = 16;
static constexpr size_t MODE_LEN = 16;
static constexpr size_t FAULTS_LEN = 16;

// Layout Constants (used by UI drawing)
static const int LINE1_Y       = 15;
static const int LINE2_Y       = LINE1_Y + 55;
static const int LINE3_Y       = LINE2_Y + 35;
static const int LINE4_Y       = LINE3_Y + 35;
static const int LINE_LEFT_X   = 5;
static const int VALUES_X      = 105;

// Extern references to canvases and UI state defined in main.cpp
extern M5Canvas img0;
extern M5Canvas img1;
extern M5Canvas img1a;
extern M5Canvas img2;

extern bool uiUpdatingBand;

// UI drawing functions (implemented in ui.cpp)
void showStatusLine(const char* text, int color);
void showConnectionStatus(bool wifiOk, bool catOk, bool kxpaOk);
void updateConnectionUI(bool wifiOk, bool catOk, bool kxpaOk);
void showPowerOffWarning();
void drawLeftSprite(const char* band, const char* power, const char* temp, const char* swr, bool catConn);
void drawRightSprite(const char* antRaw, const char* mode, const char* faults, const char* voltage);

#endif // UI_H
