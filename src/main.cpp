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


---------------------------------------------------------------------------------
*/

#include <M5Unified.h>
#include "KXPA100Controller.h"
#include "CatWifiClient.h"
#include "secrets.h"
#include "ui.h"

#define TITLE_VERSION   "KXPA100 Control"
#define MIN_POS         0      
#define MAX_POS         10     

// Serial Configuration
#define RX_PIN          16
#define TX_PIN          17
#define BAUD_RATE       38400  
#define DELAY_COMM_MS   20     
#define INVERTED        true   
#define BAUD_DEBUG      115200 

// Timing Constants
#define DISPLAY_UPDATE_MS       500
#define POWEROFF_TIMEOUT_MS     30000  // 30 seconds
#define POWEROFF_WARNING_MS     25000  // Warn at 25 seconds
#define BACKEND_POLL_MS         200    // Reduced from 50ms - saves power
#define MUTEX_TIMEOUT_MS        50
#define SEMAPHORE_TIMEOUT_TICKS pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)

// Sprite Dimensions
#define IMG0_WIDTH      320
#define IMG0_HEIGHT     30
#define IMG1_WIDTH      160
#define IMG1_HEIGHT     180
#define IMG1a_WIDTH     160
#define IMG1a_HEIGHT    180
#define IMG2_WIDTH      320
#define IMG2_HEIGHT     30

// CAT Configuration
const unsigned long CAT_TIMEOUT_MS = 10000; 
const char* CAT_COMMAND = "f\n";


// Button Repeat Configuration
const unsigned long BTN_REPEAT_DELAY_INITIAL_MS = 400;
const unsigned long BTN_REPEAT_RATE_MS = 150;

// -----------------------------------------------------------------------------------------
// SHARED DATA STRUCT (Protected by Mutex)
// -----------------------------------------------------------------------------------------
struct SharedData {
  int bandIndex = 0;
  char bandName[BAND_NAME_LEN] = "";
  char power[VALUE_LEN] = "";
  char temp[VALUE_LEN] = "";
  char swr[VALUE_LEN] = "";
  char antenna[ANTENNA_LEN] = "";
  char mode[MODE_LEN] = "";
  char faults[FAULTS_LEN] = "";
  char voltage[VALUE_LEN] = "";
  
  bool wifiConnected = false;
  bool catConnected = false;
  bool kxpaConnected = false;
  
  // Manual band change request
  volatile bool manualChangeReq = false; 
  int manualTargetBand = 0;
  
  // Dirty flags for optimized rendering
  bool bandDirty = true;
  bool powerDirty = true;
  bool tempDirty = true;
  bool swrDirty = true;
  bool antennaDirty = true;
  bool modeDirty = true;
  bool faultsDirty = true;
  bool voltageDirty = true;
  bool connectionDirty = true;
};

SharedData sharedState;
SemaphoreHandle_t dataMutex;

// Global objects
M5Canvas img0(&M5.Lcd);
M5Canvas img1(&M5.Lcd);
M5Canvas img1a(&M5.Lcd);
M5Canvas img2(&M5.Lcd);

KXPA100Controller kxpa(Serial2, RX_PIN, TX_PIN, BAUD_RATE, DELAY_COMM_MS, INVERTED);
CatWifiClient cat(ssid, password, CAT_SERVER, RIGCTLD_PORT, CAT_TIMEOUT_MS);

// UI Local Variables
int uiBandCounter = 0;
bool uiUpdatingBand = false;
unsigned long timerDisplay = 0;
unsigned long timerLastKxpaConnection = 0;
bool powerOffWarningShown = false;

// Button Repeat Logic
unsigned long btnRepeatTimer = 0;

// -----------------------------------------------------------------------------------------
// PROTOTYPES
// -----------------------------------------------------------------------------------------
void backendTask(void * pvParameters);

// UI functions are defined in ui.cpp; prototypes and externs are available via ui.h (included above).

bool copyStringToBuffer(char* dest, size_t len, const char* src);
static bool updateFieldBuffer(char* dest, size_t len, const char* src, bool& dirtyFlag);
bool stringChanged(const char* a, const char* b);

// -----------------------------------------------------------------------------------------
// SETUP
// -----------------------------------------------------------------------------------------
void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Power.begin();
  
  Serial.begin(BAUD_DEBUG);
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(0, 0);
  M5.Lcd.println("Booting...");

  // Create Mutex for thread safety
  dataMutex = xSemaphoreCreateMutex();
  if (dataMutex == NULL) {
    Serial.println("FATAL: Failed to create mutex");
    while(1) delay(1000); // Halt
  }

  // Initialize Hardware
  kxpa.begin();
  cat.begin();

  // Initialize Sprites
  img0.setColorDepth(8); 
  img0.createSprite(IMG0_WIDTH, IMG0_HEIGHT); 
  img0.fillSprite(WHITE);
  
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
  
  // Initial Push
  img0.pushSprite(0, 0);
  img1.pushSprite(0, 30);
  img1a.pushSprite(160, 30);
  img2.pushSprite(0, 211);
  
  // Initial wait for KXPA (with timeout)
  Serial.println("Waiting for KXPA100...");
  unsigned long startWait = millis();
  while (!kxpa.checkConnection() && millis() - startWait < 5000) { 
    delay(100); 
  }
  
  if (kxpa.checkConnection()) {
    Serial.println("KXPA100 connected");
    // Initial Settings
    kxpa.setBand(5);  // Start at 20m
    kxpa.setMode("^MDA;");  // Automatic mode
  } else {
    Serial.println("KXPA100 not detected - will retry");
  }
  
  // Start Backend Task on Core 0
  BaseType_t taskCreated = xTaskCreatePinnedToCore(
    backendTask,   // Function
    "BackendTask", // Name
    8192,          // Stack size
    NULL,          // Params
    1,             // Priority
    NULL,          // Handle
    0              // Core ID (0)
  );
  
  if (taskCreated != pdPASS) {
    Serial.println("FATAL: Failed to create backend task");
    while(1) delay(1000); // Halt
  }

  timerDisplay = millis();
  timerLastKxpaConnection = millis();
}

// -----------------------------------------------------------------------------------------
// BACKEND TASK (Core 0)
// Handles WiFi, CAT, and Serial Comm
// -----------------------------------------------------------------------------------------
void backendTask(void * pvParameters) {
  int currentBandIdx = 0;
  unsigned long lastPoll = 0;

  while (true) {
    unsigned long now = millis();
    
    // Update CAT client state machine (non-blocking)
    cat.update();
    
    // Poll at reduced rate to save power
    if (now - lastPoll < BACKEND_POLL_MS) {
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    lastPoll = now;
    
    // 1. Handle Manual Band Change Request from UI
    bool manualReq = false;
    int target = 0;
    
    if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
      if (sharedState.manualChangeReq) {
        manualReq = true;
        target = sharedState.manualTargetBand;
        sharedState.manualChangeReq = false;
      }
      xSemaphoreGive(dataMutex);
    }

    // Local buffers for this iteration
    char p_bandName[BAND_NAME_LEN] = "";
    char p_power[VALUE_LEN] = "";
    char p_temp[VALUE_LEN] = "";
    char p_swr[VALUE_LEN] = "";
    char p_ant[ANTENNA_LEN] = "";
    char p_mode[MODE_LEN] = "";
    char p_fault[FAULTS_LEN] = "";
    char p_volt[VALUE_LEN] = "";
    
    bool justSwitched = false;

    if (manualReq) {
      kxpa.setBand(target);
      currentBandIdx = target;
      copyStringToBuffer(p_bandName, sizeof(p_bandName), kxpa.getBandName(target));
      justSwitched = true; 
    }

    // 2. Poll KXPA Status
    bool kxpaOk = kxpa.checkConnection();
    
    if (kxpaOk) {
      if (!justSwitched) {
        int newBand = kxpa.getBand();
        if (newBand >= 0) {  // Check for error
          currentBandIdx = newBand;
          copyStringToBuffer(p_bandName, sizeof(p_bandName), kxpa.getBandName(currentBandIdx));
        }
      }
      
      // Read other values
      kxpa.getPower(p_power, sizeof(p_power));
      kxpa.getTemperature(p_temp, sizeof(p_temp));
      kxpa.getSWR(p_swr, sizeof(p_swr));
      kxpa.getAntenna(p_ant, sizeof(p_ant));
      kxpa.getMode(p_mode, sizeof(p_mode));
      kxpa.getFaultCodes(p_fault, sizeof(p_fault));
      kxpa.getVoltage(p_volt, sizeof(p_volt));
    }

    // 3. Handle CAT Control (only if not doing manual override)
    bool wifiOk = cat.isWifiConnected();
    bool catOk = cat.isConnected();
    if (catOk && !manualReq) {
      String freqStr = cat.sendCommand(CAT_COMMAND);
      if (freqStr.length() > 0) {
        long freq = freqStr.toInt();
        int newIdx = kxpa.getBandIndexByFrequency(freq);
        
        if (newIdx >= MIN_POS && newIdx <= MAX_POS && newIdx != currentBandIdx) {
          kxpa.setBand(newIdx);
          currentBandIdx = newIdx;
          copyStringToBuffer(p_bandName, sizeof(p_bandName), kxpa.getBandName(currentBandIdx));
        }
      }
    }

    // 4. Update Shared State with Dirty Flags
    if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
      bool connChanged = (sharedState.kxpaConnected != kxpaOk) || 
                        (sharedState.catConnected != catOk) ||
                        (sharedState.wifiConnected != wifiOk);
      
      sharedState.wifiConnected = wifiOk;
      sharedState.kxpaConnected = kxpaOk;
      sharedState.catConnected = catOk;
      
      // Only update if not racing with a new manual request
      if (!sharedState.manualChangeReq) {
        if (sharedState.bandIndex != currentBandIdx || stringChanged(sharedState.bandName, p_bandName)) {
          sharedState.bandIndex = currentBandIdx;
          updateFieldBuffer(sharedState.bandName, BAND_NAME_LEN, p_bandName, sharedState.bandDirty);
        }
      }

      updateFieldBuffer(sharedState.power, VALUE_LEN, p_power, sharedState.powerDirty);
      updateFieldBuffer(sharedState.temp, VALUE_LEN, p_temp, sharedState.tempDirty);
      updateFieldBuffer(sharedState.swr, VALUE_LEN, p_swr, sharedState.swrDirty);
      updateFieldBuffer(sharedState.antenna, ANTENNA_LEN, p_ant, sharedState.antennaDirty);
      updateFieldBuffer(sharedState.mode, MODE_LEN, p_mode, sharedState.modeDirty);
      updateFieldBuffer(sharedState.faults, FAULTS_LEN, p_fault, sharedState.faultsDirty);
      updateFieldBuffer(sharedState.voltage, VALUE_LEN, p_volt, sharedState.voltageDirty);
      
      if (connChanged) {
        sharedState.connectionDirty = true;
      }
      
      xSemaphoreGive(dataMutex);
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// -----------------------------------------------------------------------------------------
// LOOP (Core 1)
// Handles UI and Buttons
// -----------------------------------------------------------------------------------------
void loop() {
  M5.update();
  
  // --- Local Data Copies ---
  bool s_wifiConn = false;
  bool s_kxpaConn = false;
  bool s_catConn = false;
  int s_bandIdx = 0;
  char s_bandName[BAND_NAME_LEN] = "";
  char s_pwr[VALUE_LEN] = "";
  char s_temp[VALUE_LEN] = "";
  char s_swr[VALUE_LEN] = "";
  char s_ant[ANTENNA_LEN] = "";
  char s_mode[MODE_LEN] = "";
  char s_fault[FAULTS_LEN] = "";
  char s_volt[VALUE_LEN] = "";
  bool anyDirty = false;

  // Read Shared Data safely
  if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
    s_wifiConn = sharedState.wifiConnected;
    s_kxpaConn = sharedState.kxpaConnected;
    s_catConn = sharedState.catConnected;
    s_bandIdx = sharedState.bandIndex;
    strncpy(s_bandName, sharedState.bandName, BAND_NAME_LEN);
    s_bandName[BAND_NAME_LEN - 1] = '\0';
    strncpy(s_pwr, sharedState.power, VALUE_LEN);
    s_pwr[VALUE_LEN - 1] = '\0';
    strncpy(s_temp, sharedState.temp, VALUE_LEN);
    s_temp[VALUE_LEN - 1] = '\0';
    strncpy(s_swr, sharedState.swr, VALUE_LEN);
    s_swr[VALUE_LEN - 1] = '\0';
    strncpy(s_ant, sharedState.antenna, ANTENNA_LEN);
    s_ant[ANTENNA_LEN - 1] = '\0';
    strncpy(s_mode, sharedState.mode, MODE_LEN);
    s_mode[MODE_LEN - 1] = '\0';
    strncpy(s_fault, sharedState.faults, FAULTS_LEN);
    s_fault[FAULTS_LEN - 1] = '\0';
    strncpy(s_volt, sharedState.voltage, VALUE_LEN);
    s_volt[VALUE_LEN - 1] = '\0';
    
    // Check if anything is dirty
    anyDirty = sharedState.bandDirty || sharedState.powerDirty || 
               sharedState.tempDirty || sharedState.swrDirty ||
               sharedState.antennaDirty || sharedState.modeDirty ||
               sharedState.faultsDirty || sharedState.voltageDirty ||
               sharedState.connectionDirty;
    
    xSemaphoreGive(dataMutex);
  }

  // --- POWER OFF LOGIC with Warning ---
  if (s_kxpaConn) {
    timerLastKxpaConnection = millis();
    powerOffWarningShown = false;
  }

  unsigned long disconnectTime = millis() - timerLastKxpaConnection;
  
  // Show warning at 25 seconds
  if (disconnectTime > POWEROFF_WARNING_MS && !powerOffWarningShown) {
    showPowerOffWarning();
    powerOffWarningShown = true;
  }
  
  // Power off at 30 seconds (unless button pressed to abort)
  if (disconnectTime > POWEROFF_TIMEOUT_MS) {
    M5.update();
    if (M5.BtnA.isPressed() || M5.BtnB.isPressed() || M5.BtnC.isPressed()) {
      Serial.println("Power-off aborted by user");
      timerLastKxpaConnection = millis(); // Reset timer
      powerOffWarningShown = false;
    } else {
      Serial.println("KXPA timeout: Powering off.");
      M5.Lcd.fillScreen(BLACK);
      M5.Lcd.setTextColor(RED);
      M5.Lcd.drawString("Powering Off...", 80, 100);
      delay(1000);
      M5.Power.powerOff();
    }
  }

  // --- Sync & UI Logic ---
  if (!uiUpdatingBand) {
    uiBandCounter = s_bandIdx;
  }

  // --- Button Handling (Non-Blocking) ---
  bool manualAction = false;

  if (!s_catConn) {
    // Check Btn A (Up)
    if (M5.BtnA.wasPressed()) {
       if (uiBandCounter < MAX_POS) uiBandCounter++;
       btnRepeatTimer = millis() + BTN_REPEAT_DELAY_INITIAL_MS;
       manualAction = true;
    } else if (M5.BtnA.isPressed() && millis() > btnRepeatTimer) {
       if (uiBandCounter < MAX_POS) uiBandCounter++;
       btnRepeatTimer = millis() + BTN_REPEAT_RATE_MS;
       manualAction = true;
    }

    // Check Btn C (Down)
    if (M5.BtnC.wasPressed()) {
       if (uiBandCounter > MIN_POS) uiBandCounter--;
       btnRepeatTimer = millis() + BTN_REPEAT_DELAY_INITIAL_MS;
       manualAction = true;
    } else if (M5.BtnC.isPressed() && millis() > btnRepeatTimer) {
       if (uiBandCounter > MIN_POS) uiBandCounter--;
       btnRepeatTimer = millis() + BTN_REPEAT_RATE_MS;
       manualAction = true;
    }
    
    // Check Btn B (OK/Set)
    if (M5.BtnB.wasPressed()) {
      if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
        sharedState.manualTargetBand = uiBandCounter;
        sharedState.manualChangeReq = true;
        
        // Optimistic update
        sharedState.bandIndex = uiBandCounter;
        updateFieldBuffer(sharedState.bandName, BAND_NAME_LEN, kxpa.getBandName(uiBandCounter), sharedState.bandDirty);
        
        xSemaphoreGive(dataMutex);
      }
      
      s_bandIdx = uiBandCounter;
      strncpy(s_bandName, kxpa.getBandName(uiBandCounter), BAND_NAME_LEN);
      s_bandName[BAND_NAME_LEN - 1] = '\0';
      
      uiUpdatingBand = false;
      timerDisplay = 0;
    }
  }

  if (manualAction) {
    uiUpdatingBand = true;
    timerDisplay = 0; 
  }

  // --- Display Update Logic (with Dirty Flags) ---
  bool forceUpdate = (millis() - timerDisplay > DISPLAY_UPDATE_MS) || (timerDisplay == 0);
  
  if (forceUpdate || anyDirty) {
    timerDisplay = millis();

    if (!s_kxpaConn) {
      updateConnectionUI(s_wifiConn, s_catConn, s_kxpaConn);

      // Clear dirty flags
      if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
        sharedState.connectionDirty = false;
        xSemaphoreGive(dataMutex);
      }
      return;
    }

    // Top Status Line & Bottom Menu (only if connection state changed)
    if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
      if (sharedState.connectionDirty || forceUpdate) {
        updateConnectionUI(sharedState.wifiConnected, sharedState.catConnected, sharedState.kxpaConnected);
        sharedState.connectionDirty = false;
      }
      xSemaphoreGive(dataMutex);
    }

    const char* dispBandName = uiUpdatingBand ? kxpa.getBandName(uiBandCounter) : s_bandName;
    
    drawLeftSprite(dispBandName, s_pwr, s_temp, s_swr, s_catConn);
    drawRightSprite(s_ant, s_mode, s_fault, s_volt);
    
    // Clear all dirty flags
    if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
      sharedState.bandDirty = false;
      sharedState.powerDirty = false;
      sharedState.tempDirty = false;
      sharedState.swrDirty = false;
      sharedState.antennaDirty = false;
      sharedState.modeDirty = false;
      sharedState.faultsDirty = false;
      sharedState.voltageDirty = false;
      xSemaphoreGive(dataMutex);
    }
  }
}

// -----------------------------------------------------------------------------------------
// HELPER FUNCTIONS
// -----------------------------------------------------------------------------------------

// UI functions moved to src/ui.cpp
// Implementations of showStatusLine, showConnectionStatus,
// updateConnectionUI, showPowerOffWarning, drawLeftSprite,
// and drawRightSprite are now in ui.cpp

bool copyStringToBuffer(char* dest, size_t len, const char* src) {
  if (src == nullptr) {
    src = "";
  }
  if (strcmp(dest, src) == 0) {
    return false;
  }
  strncpy(dest, src, len);
  dest[len - 1] = '\0';
  return true;
}

static bool updateFieldBuffer(char* dest, size_t len, const char* src, bool& dirtyFlag) {
  if (copyStringToBuffer(dest, len, src)) {
    dirtyFlag = true;
    return true;
  }
  return false;
}

bool stringChanged(const char* a, const char* b) {
  return strcmp(a, b) != 0;
}
