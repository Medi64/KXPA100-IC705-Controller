/*
---------------------------------------------------------------------------------
KXPA100 Remote Control via IC-705 & M5 Stack
---------------------------------------------------------------------------------

Author: 15.08.2025, René Mederlet, HB9HGW

This software enables remote control of the Elecraft KXPA100 HF amplifier via
an ICOM IC-705 transceiver. Band switching is performed automatically by reading
the current frequency of the IC-705 through a CAT server.Alternatively, manual band
selection is possible using the three buttons on the M5Stack Core.

There are two methods to switch bands with the KXPA100:
1.  Read the current frequency of the IC-705 from the CAT server, then determine
    the corresponding band using the software’s reference table. 

2.  Send the received frequency directly to the KXPA100 using the ^MT command.
    The KXPA100 will then recall the appropriate band from its internal tuning memory.

Both methods are supported, but the second method is preferred because it more
accurately sets the ATU’s capacitor (C) and inductor (L) settings for
the selected frequency.

The Band-Table:

    const KXPA100Controller::BandInfo KXPA100Controller::_bandTable[] = {
      {1800000L,   2000000L,   "160m", "^BN00;", "^AN1;"},
      {3500000L,   3800000L,   "80m",  "^BN01;", "^AN1;"},
      {5351500L,   5366500L,   "60m",  "^BN02;", "^AN1;"},
      {7000000L,   7200000L,   "40m",  "^BN03;", "^AN1;"},
      {10100000L,  10150000L,  "30m",  "^BN04;", "^AN1;"},
      {14000000L,  14350000L,  "20m",  "^BN05;", "^AN1;"},
      {18068000L,  18168000L,  "17m",  "^BN06;", "^AN1;"},
      {21000000L,  21450000L,  "15m",  "^BN07;", "^AN1;"},
      {24890000L,  24990000L,  "12m",  "^BN08;", "^AN1;"},
      {28000000L,  29700000L,  "10m",  "^BN09;", "^AN1;"},
      {50000000L,  52000000L,  "6m",   "^BN10;", "^AN2;"}
    };

In fact, it would also work without the ^ANx commands, because the KXPA100
will automatically switch to the correct antenna when the band is changed.
However, this informaiton needs to be configured in the KXPA100 with tool
from Elecraft. The ^ANx commands are only sent to the KXPA100 to ensure that
the correct antenna is selected, even if the KXPA100 has not been configured
with the Elecraft tool.

Equipment:
  * IC-705              => Sends current frequency data via CAT protocol
  * CAT Server          => e.g., wfview or SDR-Control)
  * Elecrafzt KXPA100   => Controlled via serial interface
  * M5Stack Core        => Displays information and allows band switching

M5Stack Display Informaion:
  * Status Line         => CAT server connection or manual control
  * Left Window         => Band name, power, temperature, SWR, mode, error codes
                           and supply voltage KXPA100
  * Right Window        => Antenna, operating mode, fault codes, supply voltage
  * Bottom Menu         => 3 Buttons for Band –, OK, Band +

---------------------------------------------------------------------------------
TODO and Remarks:
- If you know the frequency, it is better to band switch with the ^MT command,
  because ^MT also sets ATU settings memorized for that frequency. 

- ANx information is not needed, if this is set correctly with the KXPA tool
  from Elecraft.

- More save method of WiFi credentilas handling is needed. E.g. use Webserver
  or SD card to store credentials. Store the credentials in the NVM. "Preferences.h"
  supports this.

---------------------------------------------------------------------------------
Version History

v1.0.7.1
- Added PowerOff after 30 seconds inactivity. Added header text to outline
  SW arcitecture and functionality.

  v1.0.8 
- improved button handling to allow count-up/down when button is keeping pressed.
- Wifi time out increased to 20 seconds. Longer retry delay for WiFi and CAT-server
- Improved debug output text and speed (115200 baud)
- Check connection with "^I;" command instead of "^RV...;"
- Manual bandpass switching in Bypass mode noe working.
- After power-up, start with 20m band

v.1.0.9
- Shorten delay after button press to 300ms for both buttons A and C
- Improve handling of CAT-server connection timeouts

v1.1.0
- Wait for KXPA100 to boot properly before sending first band command after power-up
- Added timeout for KXPA100 connection check in setup()
- introduced secrets.h to store WiFi credentials and other sensitive data
- Removed initial settings in the main loop - now integrated in setup()

---------------------------------------------------------------------------------
*/

#include <M5Unified.h>
#include "KXPA100Controller.h"
#include "CatWifiClient.h"
#include "secrets.h"          // Datei mit WiFi-SSID und Passwort


#define TITLE_VERSION   "KXPA100 Control"
#define MIN_POS         0      // Kleinster Band-Index entspricht 160m
#define MAX_POS         10     // Grösster Band-Index entspricht 6m

#define RX_PIN          16
#define TX_PIN          17
#define BAUD_RATE       38400  // Baudrate für KXPA100
#define DELAY           20     // Delay Kommandoübertragung zu KXPA100
#define INVERTED        true   // Invertierte RX/TX-Pins für Serial2 (KXPA100 benötigt das)
#define BAUD_DEBUG_PRINT 115200 // Baudrate für Debug-Ausgaben

// Display und PowerOff Timer
#define DISPLAYUPDATE   500         // ms
#define POWEROFF        30 * 1000   // PowerOff nach 30 Sekunden Inaktivität

// Sprite grössen
#define IMG0_WIDTH      320
#define IMG0_HEIGHT     30
#define IMG1_WIDTH      160
#define IMG1_HEIGHT     180
#define IMG1a_WIDTH     160
#define IMG1a_HEIGHT    180
#define IMG2_WIDTH      320
#define IMG2_HEIGHT     30

// CAT-Server-Konfiguration
const char* CAT_SERVER   = "192.168.188.33";
const uint16_t RIGCTLD_PORT = 2020;
const unsigned long TIMEOUT = 10000; // 10 Sekunden
const char* CAT_COMMAND = "f\n";     // Frequenzabfrage

// Debug
const bool debug = false;


// Sprite-Layout
const int line1_Y       = 15;
const int line2_Y       = line1_Y + 55;
const int line3_Y       = line2_Y + 35;
const int line4_Y       = line3_Y + 35;
const int allLineLeft_X = 5;
const int values_x      = 105;

// Globale Variablen
int bandCounter         = 0;
//bool initial            = true;
bool updatingBand;
unsigned long timer1    = millis(); // Display-Update Timer
unsigned long timer2    = millis(); // PowerOff timer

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
  Serial.begin(BAUD_DEBUG_PRINT);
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
  
  // Wait for KXPA to boot properly then select with 20m band
  unsigned long startTime = millis();
    while (!kxpa.checkConnection() && millis() - startTime < 5000) {
      delay(10);
    }
    
  kxpa.setBand(5);                // Set to 20m band
  bandCounter = kxpa.getBand();   // Initialize bandCounter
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
// Sprites Left zeichnen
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
// Sprites Right zeichnen
void drawRightSprite(const String& antenna, const String& mode, const String& faults, const String& voltage) {
  img1a.fillSprite(WHITE);
  String ant = (kxpa.getAntennaCmd(bandCounter));
  img1a.setFont(&fonts::FreeSansBold24pt7b);
  img1a.setTextColor(DARKGREY);
  ant.replace("^AN1;", "ANT1");
  ant.replace("^AN2;", "ANT2");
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
    if (millis() - timer2 > POWEROFF) {
      M5.Power.powerOff(); // Switch off power
    }
    return;
  }
  
  timer2 = millis(); // Reset PowerOff timer

  if (cat.isConnected() ) {
    showStatusLine("KXPA100 Control CAT-Server");
  } else {
    showStatusLine("KXPA100 Control Manual");
  }
  
  if (!updatingBand) {
    bandCounter = kxpa.getBand();
  }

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
void handleButtonPresses(){

  if (M5.BtnA.wasPressed() || M5.BtnA.isPressed()) {
    delay(300);         // Prevent to rush-up when keep pressing the button
    if (bandCounter < MAX_POS)
      bandCounter = bandCounter + 1;
    updatingBand = true;
    updateDisplay();    
  }
  else if (M5.BtnB.wasPressed()) {
    //if (kxpa.checkConnection() && kxpa.getMode() != "Bypass") { 
    if (kxpa.checkConnection()) {   // This allows to switch band also when KXPA100 is in Bypass mode
      kxpa.setBand(bandCounter);
      updatingBand = false;
    }
    updateDisplay();
  }
  else if (M5.BtnC.wasPressed() || M5.BtnC.isPressed()) {
    delay(300);         // Prevent to rush-up when keep pressing the button
    if (bandCounter > MIN_POS)
      bandCounter = bandCounter - 1;
    updatingBand = true;
    updateDisplay();
  }
}

// -----------------------------------------------------------------------------------------
// Hauptprogramm-Schleife
// -----------------------------------------------------------------------------------------
void loop() {
  
  M5.update();
  if (cat.isConnected()) {
    // Wenn CAT -Server verbunden ist, lese Frequenz vom IC-705
    String frequenz = cat.sendCommand(CAT_COMMAND);    
    
    if (frequenz.length() > 0) {      
      // Bestimme Band anhand der Frequenz
      long freq = frequenz.toInt();
      int newBandIndex = kxpa.getBandIndexByFrequency(freq);
      
    if (newBandIndex >= MIN_POS && newBandIndex <= MAX_POS && newBandIndex != bandCounter) {
      // Bandwechsel wenn neus Band gültig und anders als bisher
      kxpa.setBand(newBandIndex);
      bandCounter = newBandIndex;
      updatingBand = true;
    } 
    }
  } else
    handleButtonPresses();
  updateDisplay();
}
