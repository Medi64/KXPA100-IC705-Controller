#ifndef UI_H
#define UI_H

#include <M5Unified.h>
#include <stddef.h>

// Shared fixed-size buffer lengths
static constexpr size_t BAND_NAME_LEN = 16;
static constexpr size_t VALUE_LEN     = 8;
static constexpr size_t ANTENNA_LEN   = 16;
static constexpr size_t MODE_LEN      = 16;
static constexpr size_t FAULTS_LEN    = 16;

class DisplayUI {
public:
  DisplayUI();

  void begin();
  void showBootScreen();
  void showPowerOffWarning();
  void showPowerOffScreen();
  void showConfigScreen(const String& title, const String& prompt, const String& secondary = "");

  void showStatusLine(const char* text, int color);
  void showConnectionStatus(bool wifiOk, bool catOk, bool kxpaOk);
  void updateConnectionUI(bool wifiOk, bool catOk, bool kxpaOk);
  void drawLeftSprite(const char* band, const char* power, const char* temp,
                      const char* swr, bool catConn, bool updatingBand);
  void drawRightSprite(const char* antenna, const char* mode,
                       const char* faults, const char* voltage);

private:
  // Sprite dimensions
  static constexpr int IMG0_WIDTH   = 320;
  static constexpr int IMG0_HEIGHT  = 30;
  static constexpr int IMG1_WIDTH   = 160;
  static constexpr int IMG1_HEIGHT  = 180;
  static constexpr int IMG1A_WIDTH  = 160;
  static constexpr int IMG1A_HEIGHT = 180;
  static constexpr int IMG2_WIDTH   = 320;
  static constexpr int IMG2_HEIGHT  = 30;

  // Layout coordinates
  static constexpr int LINE1_Y     = 15;
  static constexpr int LINE2_Y     = LINE1_Y + 55;
  static constexpr int LINE3_Y     = LINE2_Y + 35;
  static constexpr int LINE4_Y     = LINE3_Y + 35;
  static constexpr int LINE_LEFT_X = 5;
  static constexpr int VALUES_X    = 105;

  M5Canvas _img0;
  M5Canvas _img1;
  M5Canvas _img1a;
  M5Canvas _img2;
};

#endif // UI_H
