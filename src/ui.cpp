#include "ui.h"
#include <Arduino.h> // for String

// UI drawing helpers for the current screen layout.

void showPowerOffWarning() {
  // Draw the shutdown warning banner across the lower third of the screen.
  M5.Lcd.fillRect(0, 80, 320, 80, RED);
  M5.Lcd.setTextColor(WHITE);
  M5.Lcd.setTextSize(2);
  M5.Lcd.drawString("KXPA DISCONNECTED", 20, 90);
  M5.Lcd.drawString("Press any button", 30, 120);
  M5.Lcd.drawString("to abort shutdown", 25, 140);
}

void showStatusLine(const char* text, int color) {
  // Center the status text in the top sprite and publish it immediately.
  img0.fillSprite(color);
  img0.setFont(&fonts::FreeSans12pt7b);
  img0.setTextColor(WHITE);

  int16_t textWidth  = img0.textWidth(text);
  int16_t textHeight = img0.fontHeight();
  int16_t x = (img0.width()  - textWidth)  / 2;
  int16_t y = (img0.height() - textHeight) / 2;

  img0.drawString(text, x, y);
  img0.pushSprite(0, 0);
}

void showConnectionStatus(bool wifiOk, bool catOk, bool kxpaOk) {
  // Convert the current link state into the top-line status message.
  char statusText[48] = "";
  int statusColor = BLUE;

  if (!kxpaOk) {
    if (wifiOk) {
      snprintf(statusText, sizeof(statusText), "KXPA OFFLINE | WIFI OK");
      statusColor = RED;
    } else {
      snprintf(statusText, sizeof(statusText), "KXPA OFFLINE | NO WIFI");
      statusColor = RED;
    }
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

void updateConnectionUI(bool wifiOk, bool catOk, bool kxpaOk) {
  // Refresh the status bar first so connection changes are visible at once.
  showConnectionStatus(wifiOk, catOk, kxpaOk);

  // Only the active control mode gets button labels in the bottom bar.
  if (catOk) {
    img2.fillSprite(DARKGREEN);
    img2.pushSprite(0, 211);
  } else if (kxpaOk) {
    img2.fillSprite(BLUE);
    img2.setTextColor(WHITE);
    img2.drawString("Band -", 30, 4);
    img2.drawString("OK", 138, 4);
    img2.drawString("Band +", 228, 4);
    img2.pushSprite(0, 211);
  } else {
    img2.fillSprite(BLUE);
    img2.pushSprite(0, 211);
  }
}

void drawLeftSprite(const char* band, const char* power, const char* temp, const char* swr, bool catConn) {
  // Render the amplifier metrics on the left half of the display.
  img1.fillSprite(WHITE);
  img1.setFont(&fonts::FreeSansBold24pt7b);

  if (!catConn)
    img1.setTextColor(uiUpdatingBand ? RED : DARKGREY);
  else
    img1.setTextColor(DARKGREY);

  img1.drawString(band, LINE_LEFT_X, LINE1_Y);

  img1.setFont(&fonts::FreeSansBold12pt7b);
  img1.setTextColor(DARKGREY);
  img1.drawString("Power", LINE_LEFT_X, LINE2_Y);
  img1.drawString(power, VALUES_X, LINE2_Y);
  img1.drawString("Temp.", LINE_LEFT_X, LINE3_Y);
  img1.drawString(temp, VALUES_X, LINE3_Y);
  img1.drawString("SWR", LINE_LEFT_X, LINE4_Y);
  img1.drawString(swr, VALUES_X, LINE4_Y);

  img1.pushSprite(0, 30);
}

void drawRightSprite(const char* antRaw, const char* mode, const char* faults, const char* voltage) {
  // Render antenna, mode, fault, and supply data on the right half.
  img1a.fillSprite(WHITE);

  String ant = antRaw;
  ant.replace("^AN1;", "ANT1");
  ant.replace("^AN2;", "ANT2");
 
  img1a.setFont(&fonts::FreeSansBold24pt7b);
  img1a.setTextColor(DARKGREY);
  img1a.drawString(ant.c_str(), LINE_LEFT_X, LINE1_Y);

  img1a.setFont(&fonts::FreeSansBold12pt7b);
  img1a.setTextColor(DARKGREY);
  img1a.drawString(mode, LINE_LEFT_X, LINE2_Y);
  img1a.drawString(faults, LINE_LEFT_X, LINE3_Y);
  char supplyText[VALUE_LEN + 16];
  snprintf(supplyText, sizeof(supplyText), "Supply %sV", voltage);
  img1a.drawString(supplyText, LINE_LEFT_X, LINE4_Y);

  img1a.pushSprite(160, 30);
}
