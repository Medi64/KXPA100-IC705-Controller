/*
---------------------------------------------------------------------------------
KXPA100 Remote Control via IC-705 & M5 Stack
---------------------------------------------------------------------------------

Author: 15.08.2025, René Mederlet, HB9HGW

This firmware provides a compact remote control interface for the Elecraft
KXPA100 amplifier using an M5 Stack device. It combines local button controls
with wireless CAT integration for the IC-705 transceiver, monitors amplifier
status, updates the display, supports manual and CAT-driven band selection,
and safely powers off the device when the amplifier connection is lost.

Products involved:
- ICOM IC-705
- Elecraft KXPA100
- M5 Stack

Architecture overview:

1. Core 1 (UI Task): Handles button inputs, updates the display, and keeps the user
   interface responsive even when backend communication is busy. It also performs
   local band selection logic and visual feedback for connection status.

2. Core 0 (Backend Task): Manages WiFi and CAT communication with the IC-705,
   polls the KXPA100 amplifier for status, and applies band changes requested by
   the UI or CAT control. Shared state is synchronized with Core 1 using a mutex
   to prevent concurrent access issues.

More information is available in the README.md file.

---------------------------------------------------------------------------------
*/

#include <M5Unified.h>
#include <Preferences.h>
#include "KXPA100Controller.h"
#include "CatWifiClient.h"
#include "ui.h"
#include "network_config.h"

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
CatWifiClient cat;
Preferences prefs;

DeviceConfig deviceConfig;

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

void loadConfiguration();
void saveConfiguration();
void showConfigScreen(const String& title, const String& prompt, const String& secondary = "");
String promptForConfigValue(const String& prompt, const String& displayPrompt, bool allowEmpty = false);
void enterConfigMode();

// UI functions are defined in ui.cpp; prototypes and externs are available via ui.h (included above).

bool copyStringToBuffer(char* dest, size_t len, const String& src);
bool copyStringToBuffer(char* dest, size_t len, const char* src);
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

  // Load stored configuration and optionally enter configuration mode
  loadConfiguration();
  bool enterConfig = !deviceConfig.valid();
  M5.update();
  if (M5.BtnA.isPressed() && M5.BtnC.isPressed()) {
    enterConfig = true;
  }

  if (enterConfig) {
    enterConfigMode();
    saveConfiguration();
  }

  // Initialize Hardware
  kxpa.begin();
  cat.setConfig(deviceConfig.ssid, deviceConfig.password, deviceConfig.serverIP, deviceConfig.port, CAT_TIMEOUT_MS);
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
    // Initial settings for band and Mode
    // Start at 20m
    kxpa.setBand(5);
    // Manual mode
    kxpa.setMode("^MDM;");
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

    // Local vars for this iteration - pre-reserve to avoid fragmentation
    String p_bandName, p_power, p_temp, p_swr;
    String p_ant, p_mode, p_fault, p_volt;
    p_bandName.reserve(8);
    p_power.reserve(8);
    p_temp.reserve(8);
    p_swr.reserve(8);
    p_ant.reserve(16);
    p_mode.reserve(16);
    p_fault.reserve(16);
    p_volt.reserve(8);
    
    bool justSwitched = false;

    if (manualReq) {
      kxpa.setBand(target);
      currentBandIdx = target;
      p_bandName = kxpa.getBandName(target);
      justSwitched = true; 
    }

    // 2. Poll KXPA Status
    bool kxpaOk = kxpa.checkConnection();
    
    if (kxpaOk) {
      if (!justSwitched) {
        int newBand = kxpa.getBand();
        if (newBand >= 0) {  // Check for error
          currentBandIdx = newBand;
          p_bandName = kxpa.getBandName(currentBandIdx);
        }
      }
      
      // Read other values
      p_power = kxpa.getPower();
      p_temp  = kxpa.getTemperature();
      p_swr   = kxpa.getSWR();
      p_ant   = kxpa.getAntenna();
      p_mode  = kxpa.getMode();
      p_fault = kxpa.getFaultCodes();
      p_volt  = kxpa.getVoltage();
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
          p_bandName = kxpa.getBandName(currentBandIdx);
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
        if (sharedState.bandIndex != currentBandIdx || stringChanged(sharedState.bandName, p_bandName.c_str())) {
          sharedState.bandIndex = currentBandIdx;
          copyStringToBuffer(sharedState.bandName, BAND_NAME_LEN, p_bandName);
          sharedState.bandDirty = true;
        }
      }

      if (copyStringToBuffer(sharedState.power, VALUE_LEN, p_power)) {
        sharedState.powerDirty = true;
      }
      if (copyStringToBuffer(sharedState.temp, VALUE_LEN, p_temp)) {
        sharedState.tempDirty = true;
      }
      if (copyStringToBuffer(sharedState.swr, VALUE_LEN, p_swr)) {
        sharedState.swrDirty = true;
      }
      if (copyStringToBuffer(sharedState.antenna, ANTENNA_LEN, p_ant)) {
        sharedState.antennaDirty = true;
      }
      if (copyStringToBuffer(sharedState.mode, MODE_LEN, p_mode)) {
        sharedState.modeDirty = true;
      }
      if (copyStringToBuffer(sharedState.faults, FAULTS_LEN, p_fault)) {
        sharedState.faultsDirty = true;
      }
      if (copyStringToBuffer(sharedState.voltage, VALUE_LEN, p_volt)) {
        sharedState.voltageDirty = true;
      }
      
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
        copyStringToBuffer(sharedState.bandName, BAND_NAME_LEN, kxpa.getBandName(uiBandCounter));
        sharedState.bandDirty = true;
        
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

void showConfigScreen(const String& title, const String& prompt, const String& secondary) {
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

String promptForConfigValue(const String& prompt, const String& displayPrompt, bool allowEmpty) {
  while (true) {
    while (Serial.available()) {
      Serial.read();
    }

    Serial.println();
    Serial.println(prompt);
    Serial.print("> ");
    showConfigScreen("CONFIG MODE", displayPrompt, "Type your response in the terminal and press Enter.");

    String input = "";
    while (true) {
      while (!Serial.available()) {
        M5.update();
        delay(10);
      }
      char c = Serial.read();
      if (c == '\r' || c == '\n') {
        break;
      } else if (c == '\b' || c == 0x7F) {
        if (input.length() > 0) {
          input.remove(input.length() - 1);
          Serial.print("\b \b");
        }
      } else {
        input += c;
        Serial.print(c);
      }
    }
    input.trim();
    Serial.print("You entered: ");
    Serial.println(input);
    showConfigScreen("CONFIG MODE", displayPrompt, "You entered: " + input);

    if (input.length() > 0 || allowEmpty) {
      return input;
    }

    Serial.println("Input cannot be empty. Please try again.");
    showConfigScreen("CONFIG MODE", "Input cannot be empty.", displayPrompt);
    delay(500);
  }
}

void loadConfiguration() {
  prefs.begin("config", true);
  deviceConfig.ssid = prefs.getString("ssid", "");
  deviceConfig.password = prefs.getString("password", "");
  deviceConfig.serverIP = prefs.getString("server", "");
  deviceConfig.port = prefs.getUInt("port", 0);
  prefs.end();

  if (deviceConfig.valid()) {
    Serial.println("Loaded configuration from non-volatile memory.");
    Serial.print("SSID: ");
    Serial.println(deviceConfig.ssid);
    Serial.print("CAT server: ");
    Serial.print(deviceConfig.serverIP);
    Serial.print(":");
    Serial.println(deviceConfig.port);
  } else {
    Serial.println("No valid configuration found.");
  }
}

void saveConfiguration() {
  prefs.begin("config", false);
  prefs.putString("ssid", deviceConfig.ssid);
  prefs.putString("password", deviceConfig.password);
  prefs.putString("server", deviceConfig.serverIP);
  prefs.putUInt("port", deviceConfig.port);
  prefs.putBool("configured", true);
  prefs.end();

  Serial.println("Configuration saved to non-volatile memory.");
  Serial.print("SSID: ");
  Serial.println(deviceConfig.ssid);
  Serial.print("CAT server: ");
  Serial.print(deviceConfig.serverIP);
  Serial.print(":");
  Serial.println(deviceConfig.port);
}

void enterConfigMode() {
  Serial.println("Entering configuration mode.");
  showConfigScreen("CONFIG MODE", "Entering configuration mode.", "Use the terminal to enter values.");
  delay(1000);

  deviceConfig.ssid = promptForConfigValue("Enter WiFi SSID:", "WiFi SSID:");
  deviceConfig.password = promptForConfigValue("Enter WiFi password (leave blank if none):", "WiFi password:", true);
  deviceConfig.serverIP = promptForConfigValue("Enter CAT server IP address:", "CAT server IP:");

  while (true) {
    String portText = promptForConfigValue("Enter CAT server port:", "CAT server port:");
    portText.trim();
    int portValue = portText.toInt();
    if (portValue > 0 && portValue <= 65535) {
      deviceConfig.port = static_cast<uint16_t>(portValue);
      break;
    }
    Serial.println("Invalid port value. Please enter a number between 1 and 65535.");
    showConfigScreen("CONFIG MODE", "Invalid port value.", "Enter a number between 1 and 65535.");
  }

  Serial.println("All configuration values received.");
  showConfigScreen("CONFIG SAVED", "Configuration completed.", "Restarting normal operation...");
  delay(1500);
}

bool copyStringToBuffer(char* dest, size_t len, const String& src) {
  if (strcmp(dest, src.c_str()) == 0) {
    return false;
  }
  src.toCharArray(dest, len);
  dest[len - 1] = '\0';
  return true;
}

bool copyStringToBuffer(char* dest, size_t len, const char* src) {
  if (strcmp(dest, src) == 0) {
    return false;
  }
  strncpy(dest, src, len);
  dest[len - 1] = '\0';
  return true;
}

bool stringChanged(const char* a, const char* b) {
  return strcmp(a, b) != 0;
}
