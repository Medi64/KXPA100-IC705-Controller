#include "ui.h"
#include <stdio.h>

DisplayUI::DisplayUI()
  : _img0(&M5.Lcd)
  , _img1(&M5.Lcd)
  , _img1a(&M5.Lcd)
  , _img2(&M5.Lcd)
{ }

void DisplayUI::begin() {
  _img0.setColorDepth(8);
  _img0.createSprite(IMG0_WIDTH, IMG0_HEIGHT);
  _img0.fillSprite(WHITE);

  _img1.setColorDepth(8);
  _img1.setTextSize(1);
  _img1.createSprite(IMG1_WIDTH, IMG1_HEIGHT);
  _img1.fillSprite(WHITE);

  _img1a.setColorDepth(8);
  _img1a.createSprite(IMG1A_WIDTH, IMG1A_HEIGHT);
  _img1a.fillSprite(WHITE);

  _img2.setColorDepth(8);
  _img2.setFont(&fonts::FreeSans12pt7b);
  _img2.createSprite(IMG2_WIDTH, IMG2_HEIGHT);

  _img0.pushSprite(0, 0);
  _img1.pushSprite(0, 30);
  _img1a.pushSprite(160, 30);
  _img2.pushSprite(0, 211);
}

void DisplayUI::showBootScreen() {
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(0, 0);
  M5.Lcd.println("Booting...");
}

void DisplayUI::showPowerOffWarning() {
  M5.Lcd.fillRect(0, 80, 320, 80, RED);
  M5.Lcd.setTextColor(WHITE);
  M5.Lcd.setTextSize(2);
  M5.Lcd.drawString("KXPA DISCONNECTED", 20, 90);
  M5.Lcd.drawString("Press any button", 30, 120);
  M5.Lcd.drawString("to abort shutdown", 25, 140);
}

void DisplayUI::showPowerOffScreen() {
  M5.Lcd.fillScreen(BLACK);
  M5.Lcd.setTextColor(RED);
  M5.Lcd.setTextSize(2);
  M5.Lcd.drawString("Powering Off...", 80, 100);
}

void DisplayUI::showConfigScreen(const String& title, const String& prompt, const String& secondary) {
  M5.Lcd.fillScreen(BLACK);
  M5.Lcd.setTextSize(2);
  M5.Lcd.setTextColor(WHITE);
  M5.Lcd.setCursor(0, 0);
  M5.Lcd.println(title);
  M5.Lcd.setTextSize(1);
  M5.Lcd.println();
  M5.Lcd.println(prompt);
  if (secondary.length() > 0) {
    M5.Lcd.println();
    M5.Lcd.println(secondary);
  }
}

void DisplayUI::showStatusLine(const char* text, int color) {
  _img0.fillSprite(color);
  _img0.setFont(&fonts::FreeSans12pt7b);
  _img0.setTextColor(WHITE);

  int16_t textWidth  = _img0.textWidth(text);
  int16_t textHeight = _img0.fontHeight();
  int16_t x = (_img0.width()  - textWidth)  / 2;
  int16_t y = (_img0.height() - textHeight) / 2;

  _img0.drawString(text, x, y);
  _img0.pushSprite(0, 0);
}

void DisplayUI::showConnectionStatus(bool wifiOk, bool catOk, bool kxpaOk) {
  char statusText[48] = "";
  int statusColor = BLUE;

  if (!kxpaOk) {
    snprintf(statusText, sizeof(statusText),
             wifiOk ? "KXPA OFFLINE | WIFI OK" : "KXPA OFFLINE | NO WIFI");
    statusColor = RED;
  } else if (catOk) {
    snprintf(statusText, sizeof(statusText), "KXPA OK | CAT OK");
    statusColor = DARKGREEN;
  } else if (wifiOk) {
    snprintf(statusText, sizeof(statusText), "KXPA OK | WIFI OK");
    statusColor = BLUE;
  } else {
    snprintf(statusText, sizeof(statusText), "KXPA OK | NO WIFI");
    statusColor = BLUE;
  }

  showStatusLine(statusText, statusColor);
}

void DisplayUI::updateConnectionUI(bool wifiOk, bool catOk, bool kxpaOk) {
  showConnectionStatus(wifiOk, catOk, kxpaOk);

  if (catOk) {
    _img2.fillSprite(DARKGREEN);
    _img2.pushSprite(0, 211);
  } else if (kxpaOk) {
    _img2.fillSprite(BLUE);
    _img2.setTextColor(WHITE);
    _img2.drawString("Band -", 30, 4);
    _img2.drawString("OK", 138, 4);
    _img2.drawString("Band +", 228, 4);
    _img2.pushSprite(0, 211);
  } else {
    _img2.fillSprite(BLUE);
    _img2.pushSprite(0, 211);
  }
}

void DisplayUI::drawLeftSprite(const char* band, const char* power, const char* temp,
                               const char* swr, bool catConn, bool updatingBand) {
  _img1.fillSprite(WHITE);
  _img1.setFont(&fonts::FreeSansBold24pt7b);
  _img1.setTextColor((!catConn && updatingBand) ? RED : DARKGREY);
  _img1.drawString(band, LINE_LEFT_X, LINE1_Y);

  _img1.setFont(&fonts::FreeSansBold12pt7b);
  _img1.setTextColor(DARKGREY);
  _img1.drawString("Power", LINE_LEFT_X, LINE2_Y);
  _img1.drawString(power, VALUES_X, LINE2_Y);
  _img1.drawString("Temp.", LINE_LEFT_X, LINE3_Y);
  _img1.drawString(temp, VALUES_X, LINE3_Y);
  _img1.drawString("SWR", LINE_LEFT_X, LINE4_Y);
  _img1.drawString(swr, VALUES_X, LINE4_Y);

  _img1.pushSprite(0, 30);
}

void DisplayUI::drawRightSprite(const char* antenna, const char* mode,
                                const char* faults, const char* voltage) {
  _img1a.fillSprite(WHITE);

  _img1a.setFont(&fonts::FreeSansBold24pt7b);
  _img1a.setTextColor(DARKGREY);
  _img1a.drawString(antenna, LINE_LEFT_X, LINE1_Y);

  _img1a.setFont(&fonts::FreeSansBold12pt7b);
  _img1a.setTextColor(DARKGREY);
  _img1a.drawString(mode, LINE_LEFT_X, LINE2_Y);
  _img1a.drawString(faults, LINE_LEFT_X, LINE3_Y);

  char supplyText[VALUE_LEN + 16];
  snprintf(supplyText, sizeof(supplyText), "Supply %sV", voltage);
  _img1a.drawString(supplyText, LINE_LEFT_X, LINE4_Y);

  _img1a.pushSprite(160, 30);
}
