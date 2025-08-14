// Remote control for Elecraft KXPA100 with M5 Stack Core
// 12.08.2025, René Mederlet, HB9HGW
// Band-Definitionen jetzt in strukturierter Tabelle

#include <M5Unified.h>
#include "KXPA100Controller.h"
#include "CatWifiClient.h"

#define TITLE_VERSION   "KXPA100 Control"
#define MIN_POS         0      // Kleinster Band-Index entspricht 160m
#define MAX_POS         10     // Grösster Band-Index entspricht 6m

#define RX_PIN          16
#define TX_PIN          17
#define BAUD_RATE       38400  // Baudrate für KXPA100
#define DELAY           5      // Delay Kommandoübertragung zu KXPA100
#define INVERTED        true   // Invertierte RX/TX-Pins für Serial2 (KXPA100 benötigt das)

// Display und Timer
#define DISPLAYUPDATE   500   // ms

// Sprite grössen
#define IMG0_WIDTH      320
#define IMG0_HEIGHT     30
#define IMG1_WIDTH      160
#define IMG1_HEIGHT     180
#define IMG1a_WIDTH     160
#define IMG1a_HEIGHT    180
#define IMG2_WIDTH      320
#define IMG2_HEIGHT     30

// WLAN-Zugangsdaten
const char* ssid     = "bnz-41361";
const char* password = "mg3p-e7wh-2t8y-xtbx";

// CAT-Server-Konfiguration
const char* CAT_SERVER   = "192.168.188.33";
const uint16_t RIGCTLD_PORT = 2020;
const unsigned long TIMEOUT = 10000; // 10 Sekunden
const char* CAT_COMMAND = "f\n";     // Frequenzabfrage

// Debug
const bool debug = true;

// Unerwünschte Zeichen aus KXPA-Strings entfernen
const char* remove_char[] = { "^", "B", "N", "R", "T", "V", "M", "P", "F", "S", "W", "D" };
const int SIZE_OF_REMOVE_CHAR = sizeof(remove_char) / sizeof(remove_char[0]);

// Sprite-Layout
const int line1_Y       = 15;
const int line2_Y       = line1_Y + 55;
const int line3_Y       = line2_Y + 35;
const int line4_Y       = line3_Y + 35;
const int allLineLeft_X = 5;
const int values_x      = 105;

// Globale Variablen
int bandCounter         = 0;
bool initial            = true;
bool updatingBand;
unsigned long timer1    = millis();

// M5-Canvas Sprites
M5Canvas img0 = M5Canvas(&M5.Lcd);   // Status line
M5Canvas img1 = M5Canvas(&M5.Lcd);   // Main window left side 
M5Canvas img1a = M5Canvas(&M5.Lcd);  // Main window right side
M5Canvas img2 = M5Canvas(&M5.Lcd);   // Bottom line, Band-, OK, Band+

// Lade Instanzen
KXPA100Controller kxpa(Serial2, RX_PIN, TX_PIN, BAUD_RATE, DELAY, INVERTED);
CatWifiClient cat(ssid, password, CAT_SERVER, RIGCTLD_PORT,TIMEOUT);

// -----------------------------------------------------------------------------------------
void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Power.begin();
  
  // Starte Comm-Ports und CAT-Client
  Serial.begin(38400);
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(0, 0);
  M5.Lcd.println("Starte Verbindung zum CAT-Server");
  kxpa.begin();
  cat.begin();
  

  // Sprites anlegen
  img0.setColorDepth(8);
  img0.createSprite(IMG0_WIDTH, IMG0_HEIGHT);
  img0.fillSprite(DARKGREY);

  img1.setColorDepth(8);
  img1.setTextSize(1);
  img1.createSprite(IMG1_WIDTH, IMG1_HEIGHT);
  img1.fillSprite(WHITE);

  img1a.setColorDepth(8);
  img1a.createSprite(IMG1a_WIDTH, IMG1a_HEIGHT);
  img1a.fillSprite(WHITE);

  img2.setColorDepth(8);
  img2.setFont(&fonts::FreeSans12pt7b);
  img2.createSprite(IMG2_WIDTH, IMG2_HEIGHT);
  img2.fillSprite(DARKGREY);
  img2.setTextColor(WHITE);
  img2.drawString("Band -", 30, 4);
  img2.drawString("OK", 138, 4);
  img2.drawString("Band +", 228, 4);

  // Erstanzeige
  img0.pushSprite(0, 0);
  img1.pushSprite(0, 30);
  img1a.pushSprite(160, 30);
  img2.pushSprite(0, 211);
  
}

// -----------------------------------------------------------------------------------------
// Statuszeile
void showStatusLine(const String& text) {
  img0.fillSprite(DARKGREY);
  img0.setFont(&fonts::FreeSans12pt7b);
  img0.setTextColor(WHITE);
  img0.drawString(text, 3, 4);
  img0.pushSprite(0, 0);
}

// -----------------------------------------------------------------------------------------
// Debug-Ausgabe
void debugPrint(const String& t) {
  if (debug) Serial.println(t);
}

// -----------------------------------------------------------------------------------------
// Sprites zeichnen
void drawLeftSprite(const String& band, const String& power, const String& temp, const String& swr) {
  img1.fillSprite(WHITE);
  img1.setFont(&fonts::FreeSansBold24pt7b);
  if (!cat.isConnected())
    img1.setTextColor(updatingBand ? RED : DARKGREY);
  else
    img1.setTextColor(DARKGREY);
  img1.drawString(band, allLineLeft_X, line1_Y);
  img1.setFont(&fonts::FreeSansBold12pt7b);
  img1.setTextColor(DARKGREY);
  img1.drawString("Power", allLineLeft_X, line2_Y);
  img1.drawString(power, values_x, line2_Y);
  img1.drawString("Temp.", allLineLeft_X, line3_Y);
  img1.drawString(temp, values_x, line3_Y);
  img1.drawString("SWR", allLineLeft_X, line4_Y);
  img1.drawString(swr, values_x, line4_Y);

  img1.pushSprite(0, 30);
}

// -----------------------------------------------------------------------------------------
void drawRightSprite(const String& antenna, const String& mode, const String& faults, const String& voltage) {
  img1a.fillSprite(WHITE);
  bool antOK = ("^" + antenna + ";") == String(kxpa.getAntennaCmd(bandCounter));
  img1a.setFont(&fonts::FreeSansBold24pt7b);
  img1a.setTextColor(antOK ? DARKGREY : RED);

  String ant = antenna;
  ant.replace("AN1", "ANT1");
  ant.replace("AN2", "ANT2");
  img1a.drawString(ant, allLineLeft_X, line1_Y);

  img1a.setFont(&fonts::FreeSansBold12pt7b);
  img1a.setTextColor(DARKGREY);
  img1a.drawString(mode, allLineLeft_X, line2_Y);
  img1a.drawString(faults, allLineLeft_X, line3_Y);
  img1a.drawString("Supply " + voltage + "V", allLineLeft_X, line4_Y);

  img1a.pushSprite(160, 30);
}

// -----------------------------------------------------------------------------------------
// Anzeige komplett updaten
void updateDisplay() {
  
  if (millis() - timer1 < DISPLAYUPDATE)
    return; // to early for a display update
  else 
    timer1 = millis();
  
  if (!kxpa.checkConnection()) {
    showStatusLine("No KXPA100");
    img1.fillSprite(WHITE);
    img1a.fillSprite(WHITE);
    img1.pushSprite(0, 30);
    img1a.pushSprite(160, 30);
    return;
  } 
  if (cat.isConnected() ) {
    showStatusLine("KXPA100 Control CAT-Server");
  } else {
    showStatusLine("KXPA100 Control Manual");
  }

  //showStatusLine(TITLE_VERSION);
  
  if (!updatingBand) {
    bandCounter = kxpa.getBand();
  }

  //String band   = (kxpa.getMode() == "Bypass") ? "---" : String(kxpa.getBandName(bandCounter));
  String band   = kxpa.getBandName(bandCounter);
  String power  = kxpa.getPower();
  String temp   = kxpa.getTemperature();
  String swr    = kxpa.getSWR();
  String ant    = kxpa.getAntenna();
  String mode   = kxpa.getMode();
  String faults = kxpa.getFaultCodes();
  String volt   = kxpa.getVoltage();

  drawLeftSprite(band, power, temp, swr);
  drawRightSprite(ant, mode, faults, volt);
}

// -----------------------------------------------------------------------------------------
// Button- und Timer-Handling
void handleButtonPresses() {
  if (M5.BtnA.wasPressed()) {
    bandCounter = min(bandCounter + 1, MAX_POS);
    updatingBand = true;
    updateDisplay();
  }
  else if (M5.BtnB.wasPressed()) {
    if (kxpa.checkConnection() && kxpa.getMode() != "Bypass") {
      kxpa.setBand(bandCounter);
      updatingBand = false;
    }
    updateDisplay();
  }
  else if (M5.BtnC.wasPressed()) {
    bandCounter = max(bandCounter - 1, MIN_POS);
    updatingBand = true;
    updateDisplay();
  }
}

// -----------------------------------------------------------------------------------------
// Hauptprogramm-Schleife
// -----------------------------------------------------------------------------------------
void loop() {
  
  if (initial) {
    bandCounter = kxpa.getBand();
    updateDisplay();
    initial = false;
  }

  M5.update();

  if (cat.isConnected()) {
    // Wenn CAT -Server verbunden ist, bestimme das Band auf Basis der Frequenz
    String frequenz = cat.sendCommand(CAT_COMMAND);    
    
    if (frequenz.length() > 0) {      
      // Bestimme Band anhand der Frequenz
      long freq = frequenz.toInt();
      int newBandIndex = kxpa.getBandIndexByFrequency(freq);
      
    if (newBandIndex >= MIN_POS && newBandIndex <= MAX_POS && newBandIndex != bandCounter) {
      kxpa.setBand(newBandIndex);
      bandCounter = newBandIndex;
      updatingBand = true;
    } 
    }
  } else {
    handleButtonPresses(); 
  }
  updateDisplay();
}
