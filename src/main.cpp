/*
---------------------------------------------------------------------------------
KXPA100 Remote Control via IC-705 & M5 Stack (Multicore Version)
---------------------------------------------------------------------------------

Author: 15.08.2025, René Mederlet, HB9HGW

Description:
This software enables remote control of the Elecraft KXPA100 HF amplifier via
an ICOM IC-705 transceiver.

Architecture overview:
1. Core 1 (UI Task): Handles Button inputs and Display updates. High responsiveness.
2. Core 0 (Backend Task): Handles WiFi (CAT) and Serial (KXPA) communication.
   Data is exchanged via Mutex-protected shared variables.

Power Off Logic:
The device turns off automatically if no valid response is received from the 
KXPA100 for 30 seconds.

---------------------------------------------------------------------------------
*/

#include <M5Unified.h>
#include "KXPA100Controller.h"
#include "CatWifiClient.h"
#include "Secrets.h"           // File containing WiFi SSID and Password

#define TITLE_VERSION   "KXPA100 Control v1.2"
#define MIN_POS         0      
#define MAX_POS         10     

#define RX_PIN          16
#define TX_PIN          17
#define BAUD_RATE       38400  
#define DELAY           20     
#define INVERTED        true   
#define BAUD_DEBUG_PRINT 115200 

// Display and PowerOff Timer
#define DISPLAYUPDATE   500         // ms
#define POWEROFF        30 * 1000   // PowerOff after 30 sec of no connection to KXPA100

// Sprite sizes
#define IMG0_WIDTH      320
#define IMG0_HEIGHT     30
#define IMG1_WIDTH      160
#define IMG1_HEIGHT     180
#define IMG1a_WIDTH     160
#define IMG1a_HEIGHT    180
#define IMG2_WIDTH      320
#define IMG2_HEIGHT     30

// CAT-Server-Config
//const char* CAT_SERVER   = "192.168.188.33";
//const uint16_t RIGCTLD_PORT = 2020;
const unsigned long TIMEOUT = 10000; 
const char* CAT_COMMAND = "f\n";     

// Layout
const int line1_Y       = 15;
const int line2_Y       = line1_Y + 55;
const int line3_Y       = line2_Y + 35;
const int line4_Y       = line3_Y + 35;
const int allLineLeft_X = 5;
const int values_x      = 105;

// -----------------------------------------------------------------------------------------
// SHARED DATA STRUCT (Protected by Mutex)
// -----------------------------------------------------------------------------------------
struct SharedData {
  int bandIndex = 0;
  String bandName = "";
  String power = "0";
  String temp = "0";
  String swr = "1.0";
  String antenna = "";
  String mode = "";
  String faults = "";
  String voltage = "";
  
  bool catConnected = false;
  bool kxpaConnected = false;
  
  // Request flag: UI sets this to true if manual band change is requested
  bool manualChangeReq = false; 
  int  manualTargetBand = 0;
};

SharedData sharedState;
SemaphoreHandle_t dataMutex;

// Global objects
M5Canvas img0(&M5.Lcd);
M5Canvas img1(&M5.Lcd);
M5Canvas img1a(&M5.Lcd);
M5Canvas img2(&M5.Lcd);

KXPA100Controller kxpa(Serial2, RX_PIN, TX_PIN, BAUD_RATE, DELAY, INVERTED);
CatWifiClient cat(ssid, password, CAT_SERVER, RIGCTLD_PORT, TIMEOUT);

// UI Local Variables
int uiBandCounter = 0;
bool uiUpdatingBand = false;
unsigned long timerDisplay = 0;
unsigned long timerLastKxpaConnection = 0; // Tracks last valid answer from KXPA

// Button Repeat Logic
unsigned long btnRepeatTimer = 0;
const unsigned long btnRepeatDelayInitial = 400; // Wait before repeating
const unsigned long btnRepeatRate = 150;         // Speed of repeat

// -----------------------------------------------------------------------------------------
// PROTOTYPES
// -----------------------------------------------------------------------------------------
void backendTask(void * pvParameters);
void drawLeftSprite(const String& band, const String& power, const String& temp, const String& swr, bool catConn);
void drawRightSprite(const String& antRaw, const String& mode, const String& faults, const String& voltage);
void showStatusLine(const String& text, int color);

// -----------------------------------------------------------------------------------------
// SETUP
// -----------------------------------------------------------------------------------------
void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Power.begin();
  
  Serial.begin(BAUD_DEBUG_PRINT);
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(0, 0);
  M5.Lcd.println("Booting...");

  // Create Mutex for thread safety
  dataMutex = xSemaphoreCreateMutex();

  // Initialize Hardware
  kxpa.begin();
  cat.begin();

  // Initialize Sprites
  img0.setColorDepth(8); img0.createSprite(IMG0_WIDTH, IMG0_HEIGHT); img0.fillSprite(WHITE);
  img1.setColorDepth(8); img1.setTextSize(1); img1.createSprite(IMG1_WIDTH, IMG1_HEIGHT); img1.fillSprite(WHITE);
  img1a.setColorDepth(8); img1a.createSprite(IMG1a_WIDTH, IMG1a_HEIGHT); img1a.fillSprite(WHITE);
  img2.setColorDepth(8); img2.setFont(&fonts::FreeSans12pt7b); img2.createSprite(IMG2_WIDTH, IMG2_HEIGHT);
  
  // Initial Push
  img0.pushSprite(0, 0);
  img1.pushSprite(0, 30);
  img1a.pushSprite(160, 30);
  img2.pushSprite(0, 211);
  
  // Initial wait for KXPA (Blocking briefly in setup is ok)
  unsigned long startWait = millis();
  while (!kxpa.checkConnection() && millis() - startWait < 5000) { delay(10); }
  
  // Initial Settings
  kxpa.setBand(5);
  kxpa.setMode("^MDA;");
  
  // Start Backend Task on Core 0
  xTaskCreatePinnedToCore(
    backendTask,   // Function
    "BackendTask", // Name
    8192,          // Stack size
    NULL,          // Params
    1,             // Priority
    NULL,          // Handle
    0              // Core ID (0)
  );

  timerDisplay = millis();
  
  // Give grace period at startup (treat as connected)
  timerLastKxpaConnection = millis();
}

// -----------------------------------------------------------------------------------------
// BACKEND TASK (Core 0)
// Handles WiFi, CAT, and Serial Comm
// -----------------------------------------------------------------------------------------
void backendTask(void * pvParameters) {
  int currentBandIdx = 0;

  while (true) {
    // 1. Handle Manual Band Change Request from UI
    bool manualReq = false;
    int target = 0;
    
    // Quick lock to check request
    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(50))) {
      if (sharedState.manualChangeReq) {
        manualReq = true;
        target = sharedState.manualTargetBand;
        sharedState.manualChangeReq = false; // Reset flag
      }
      xSemaphoreGive(dataMutex);
    }

    // Local vars for this iteration
    String p_bandName = "", p_power = "", p_temp = "", p_swr = "";
    String p_ant = "", p_mode = "", p_fault = "", p_volt = "";
    bool justSwitched = false;

    if (manualReq) {
      kxpa.setBand(target);
      // OPTIMIZATION: Assume success immediately to avoid reading potentially stale HW state
      currentBandIdx = target;
      p_bandName = kxpa.getBandName(target);
      justSwitched = true; 
    }

    // 2. Poll KXPA Status
    bool kxpaOk = kxpa.checkConnection();
    
    if (kxpaOk) {
      // Only read band from hardware if we didn't just write to it.
      // Reading immediately after writing often returns the OLD band.
      if (!justSwitched) {
        currentBandIdx = kxpa.getBand();
        p_bandName = kxpa.getBandName(currentBandIdx);
      }
      
      // Read other values
      p_power    = kxpa.getPower();
      p_temp     = kxpa.getTemperature();
      p_swr      = kxpa.getSWR();
      p_ant      = kxpa.getAntenna();
      p_mode     = kxpa.getMode();
      p_fault    = kxpa.getFaultCodes();
      p_volt     = kxpa.getVoltage();
    }

    // 3. Handle CAT Control (only if not doing manual override)
    bool catOk = cat.isConnected();
    if (catOk && !manualReq) {
      String freqStr = cat.sendCommand(CAT_COMMAND);
      if (freqStr.length() > 0) {
        long freq = freqStr.toInt();
        int newIdx = kxpa.getBandIndexByFrequency(freq);
        
        // If valid band and different from current, switch
        if (newIdx >= MIN_POS && newIdx <= MAX_POS && newIdx != currentBandIdx) {
          kxpa.setBand(newIdx);
          currentBandIdx = newIdx; // Update local view
          p_bandName = kxpa.getBandName(currentBandIdx);
        }
      }
    }

    // 4. Update Shared State
    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(100))) {
      sharedState.kxpaConnected = kxpaOk;
      sharedState.catConnected = catOk;
      
      // PROTECTION: If UI has queued a NEW request while we were polling (race condition),
      // do NOT overwrite the band info with our potentially stale data.
      if (!sharedState.manualChangeReq) {
        sharedState.bandIndex = currentBandIdx;
        sharedState.bandName = p_bandName;
      }

      sharedState.power = p_power;
      sharedState.temp = p_temp;
      sharedState.swr = p_swr;
      sharedState.antenna = p_ant;
      sharedState.mode = p_mode;
      sharedState.faults = p_fault;
      sharedState.voltage = p_volt;
      xSemaphoreGive(dataMutex);
    }

    // Yield to avoid Watchdog triggers
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// -----------------------------------------------------------------------------------------
// LOOP (Core 1)
// Handles UI and Buttons
// -----------------------------------------------------------------------------------------
void loop() {
  M5.update();
  
  // --- Local Data Copies ---
  bool s_kxpaConn = false;
  bool s_catConn = false;
  int s_bandIdx = 0;
  String s_bandName, s_pwr, s_temp, s_swr, s_ant, s_mode, s_fault, s_volt;

  // Read Shared Data safely
  if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(50))) {
    s_kxpaConn = sharedState.kxpaConnected;
    s_catConn = sharedState.catConnected;
    s_bandIdx = sharedState.bandIndex;
    s_bandName = sharedState.bandName;
    s_pwr = sharedState.power;
    s_temp = sharedState.temp;
    s_swr = sharedState.swr;
    s_ant = sharedState.antenna;
    s_mode = sharedState.mode;
    s_fault = sharedState.faults;
    s_volt = sharedState.voltage;
    xSemaphoreGive(dataMutex);
  }

  // --- POWER OFF LOGIC ---
  if (s_kxpaConn) {
    timerLastKxpaConnection = millis();
  }

  if (millis() - timerLastKxpaConnection > POWEROFF) {
    Serial.println("KXPA timeout: Powering off.");
    M5.Power.powerOff();
  }

  // --- Sync & UI Logic ---
  // Sync UI counter if not currently editing
  if (!uiUpdatingBand) {
    uiBandCounter = s_bandIdx;
  }

  // --- Button Handling (Non-Blocking) ---
  bool manualAction = false;

  if (!s_catConn) { // Only allow buttons if CAT is disconnected
    
    // Check Btn A (Up)
    if (M5.BtnA.wasPressed()) {
       if (uiBandCounter < MAX_POS) uiBandCounter++;
       btnRepeatTimer = millis() + btnRepeatDelayInitial;
       manualAction = true;
    } else if (M5.BtnA.isPressed() && millis() > btnRepeatTimer) {
       if (uiBandCounter < MAX_POS) uiBandCounter++;
       btnRepeatTimer = millis() + btnRepeatRate;
       manualAction = true;
    }

    // Check Btn C (Down)
    if (M5.BtnC.wasPressed()) {
       if (uiBandCounter > MIN_POS) uiBandCounter--;
       btnRepeatTimer = millis() + btnRepeatDelayInitial;
       manualAction = true;
    } else if (M5.BtnC.isPressed() && millis() > btnRepeatTimer) {
       if (uiBandCounter > MIN_POS) uiBandCounter--;
       btnRepeatTimer = millis() + btnRepeatRate;
       manualAction = true;
    }
    
    // Check Btn B (OK/Set)
    if (M5.BtnB.wasPressed()) {
      // Send request to backend
      if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(50))) {
        sharedState.manualTargetBand = uiBandCounter;
        sharedState.manualChangeReq = true;
        
        // OPTIMISTIC UPDATE: Update Shared Data immediately to new value.
        // This ensures other threads/loops see the new state instantly.
        sharedState.bandIndex = uiBandCounter;
        sharedState.bandName = kxpa.getBandName(uiBandCounter);
        
        xSemaphoreGive(dataMutex);
      }
      
      // Update LOCAL variables immediately to prevent "Old Value" flicker in this frame
      s_bandIdx = uiBandCounter;
      s_bandName = kxpa.getBandName(uiBandCounter);
      
      uiUpdatingBand = false;
      timerDisplay = 0; // Force redraw
    }
  }

  if (manualAction) {
    uiUpdatingBand = true;
    timerDisplay = 0; 
  }

  // --- Display Update Logic ---
  if (millis() - timerDisplay > DISPLAYUPDATE || timerDisplay == 0) {
    timerDisplay = millis();

    if (!s_kxpaConn) {
      showStatusLine("No KXPA100", RED);
      img1.fillSprite(WHITE); img1.pushSprite(0, 30);
      img1a.fillSprite(WHITE); img1a.pushSprite(160, 30);
      img2.fillSprite(WHITE); img2.pushSprite(0, 211);
      return;
    }

    // Top Status Line & Bottom Menu
    if (s_catConn) {
      showStatusLine(">>  CAT Control  <<", DARKGREEN);
      img2.fillSprite(DARKGREEN);
    } else {
      showStatusLine(">>  Manual Control  <<", BLUE);
      img2.fillSprite(BLUE);
      img2.setTextColor(WHITE);
      img2.drawString("Band -", 30, 4);
      img2.drawString("OK", 138, 4);
      img2.drawString("Band +", 228, 4);
    }
    img2.pushSprite(0, 211);

    // If we are scrolling bands manually, show the UI selection (RED), 
    // otherwise show actual data (s_bandName) which we optimistically updated above.
    String dispBandName = uiUpdatingBand ? kxpa.getBandName(uiBandCounter) : s_bandName;
    
    drawLeftSprite(dispBandName, s_pwr, s_temp, s_swr, s_catConn);
    drawRightSprite(s_ant, s_mode, s_fault, s_volt);
  }
}

// -----------------------------------------------------------------------------------------
// HELPER FUNCTIONS (Drawing)
// -----------------------------------------------------------------------------------------

void showStatusLine(const String& text, int color) {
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

void drawLeftSprite(const String& band, const String& power, const String& temp, const String& swr, bool catConn) {
  img1.fillSprite(WHITE);
  img1.setFont(&fonts::FreeSansBold24pt7b);
  
  // Highlight RED if we are manually selecting a band
  if (!catConn)
    img1.setTextColor(uiUpdatingBand ? RED : DARKGREY);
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

void drawRightSprite(const String& antRaw, const String& mode, const String& faults, const String& voltage) {
  img1a.fillSprite(WHITE);
  
  String ant = antRaw;
  ant.replace("^AN1;", "ANT1");
  ant.replace("^AN2;", "ANT2");
  ant.replace("^AN1", "ANT1"); // Safety catch
  ant.replace("^AN2", "ANT2");

  img1a.setFont(&fonts::FreeSansBold24pt7b);
  img1a.setTextColor(DARKGREY);
  img1a.drawString(ant, allLineLeft_X, line1_Y);
  
  img1a.setFont(&fonts::FreeSansBold12pt7b);
  img1a.setTextColor(DARKGREY);
  img1a.drawString(mode, allLineLeft_X, line2_Y);
  img1a.drawString(faults, allLineLeft_X, line3_Y);
  img1a.drawString("Supply " + voltage + "V", allLineLeft_X, line4_Y);
  
  img1a.pushSprite(160, 30);
}

