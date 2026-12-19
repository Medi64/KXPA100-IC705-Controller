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

Architecture overview:
1. Core 1 (UI Loop): Handles button inputs, snapshots shared state, and renders
   the display outside of mutex locks.
2. Core 0 (Backend Task): Manages WiFi and CAT communication with the IC-705,
   polls the KXPA100 amplifier, and applies band changes.
---------------------------------------------------------------------------------
*/

#include <M5Unified.h>
#include <Preferences.h>
#include "KXPA100Controller.h"
#include "CatWifiClient.h"
#include "ui.h"
#include "network_config.h"

// Band Index Limits
static constexpr int MIN_POS = 0;
static constexpr int MAX_POS = 10;

// Serial Configuration
static constexpr int      RX_PIN        = 16;
static constexpr int      TX_PIN        = 17;
static constexpr uint32_t BAUD_RATE     = 38400;
static constexpr uint16_t DELAY_COMM_MS = 20;
static constexpr bool     INVERTED      = true;
static constexpr uint32_t BAUD_DEBUG    = 115200;

// Timing Constants
static constexpr unsigned long DISPLAY_UPDATE_MS   = 500;
static constexpr unsigned long POWEROFF_TIMEOUT_MS = 30000;
static constexpr unsigned long POWEROFF_WARNING_MS = 25000;
static constexpr unsigned long BACKEND_POLL_MS     = 200;
static constexpr uint32_t      MUTEX_TIMEOUT_MS    = 50;
static constexpr TickType_t    SEMAPHORE_TIMEOUT_TICKS = pdMS_TO_TICKS(MUTEX_TIMEOUT_MS);

// CAT Configuration
static constexpr uint16_t CAT_TIMEOUT_MS = 1000;
static const char* const  CAT_COMMAND    = "f\n";

// Button Repeat Configuration
static constexpr unsigned long BTN_REPEAT_DELAY_INITIAL_MS = 400;
static constexpr unsigned long BTN_REPEAT_RATE_MS          = 150;

// -----------------------------------------------------------------------------------------
// SHARED DATA STRUCT (Protected by dataMutex)
// -----------------------------------------------------------------------------------------
struct SharedData {
  int bandIndex = 0;
  char bandName[BAND_NAME_LEN] = "";
  char power[VALUE_LEN]        = "";
  char temp[VALUE_LEN]         = "";
  char swr[VALUE_LEN]          = "";
  char antenna[ANTENNA_LEN]    = "";
  char mode[MODE_LEN]          = "";
  char faults[FAULTS_LEN]      = "";
  char voltage[VALUE_LEN]      = "";

  bool wifiConnected = false;
  bool catConnected  = false;
  bool kxpaConnected = false;

  // Manual band change request from UI to Backend
  bool manualChangeReq = false;
  int manualTargetBand = 0;

  // Monotonic version counters replace per-field dirty flags
  uint32_t dataVersion = 0;
  uint32_t connVersion = 0;
};

SharedData sharedState;
SemaphoreHandle_t dataMutex = nullptr;

// Global subsystems
DisplayUI ui;
KXPA100Controller kxpa(Serial2, RX_PIN, TX_PIN, BAUD_RATE, DELAY_COMM_MS, INVERTED);
CatWifiClient cat;
Preferences prefs;
DeviceConfig deviceConfig;

// UI Local Variables (Core 1 only)
int uiBandCounter = 0;
bool uiUpdatingBand = false;
unsigned long timerDisplay = 0;
unsigned long timerLastKxpaConnection = 0;
bool powerOffWarningShown = false;

// Rollover-safe Button Repeat State (Core 1 only)
unsigned long btnRepeatLastTime = 0;
unsigned long btnRepeatInterval = BTN_REPEAT_DELAY_INITIAL_MS;

// -----------------------------------------------------------------------------------------
// PROTOTYPES
// -----------------------------------------------------------------------------------------
void backendTask(void* pvParameters);
void loadConfiguration();
void saveConfiguration();
String promptForConfigValue(const String& prompt, const String& displayPrompt, bool allowEmpty = false);
void enterConfigMode();
bool copyStringToBuffer(char* dest, size_t len, const char* src);

// -----------------------------------------------------------------------------------------
// SETUP
// -----------------------------------------------------------------------------------------
void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Power.begin();

  Serial.begin(BAUD_DEBUG);
  ui.showBootScreen();

  dataMutex = xSemaphoreCreateMutex();
  if (dataMutex == nullptr) {
    Serial.println("FATAL: Failed to create mutex");
    while (true) delay(1000);
  }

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

  kxpa.begin();
  cat.setConfig(deviceConfig.ssid, deviceConfig.password,
                deviceConfig.serverIP, deviceConfig.port, CAT_TIMEOUT_MS);
  cat.begin();

  ui.begin();

  // Initial wait for KXPA100 (with 5-second timeout)
  Serial.println("Waiting for KXPA100...");
  unsigned long startWait = millis();
  bool kxpaReady = false;
  while (millis() - startWait < 5000) {
    if (kxpa.checkConnection()) {
      kxpaReady = true;
      break;
    }
    delay(100);
  }

  if (kxpaReady) {
    Serial.println("KXPA100 connected");
    kxpa.setBand(5);          // Start at 20m
    kxpa.setMode("^MDM;");    // Manual mode
  } else {
    Serial.println("KXPA100 not detected - will retry");
  }

  BaseType_t taskCreated = xTaskCreatePinnedToCore(
    backendTask,
    "BackendTask",
    8192,
    nullptr,
    1,
    nullptr,
    0
  );

  if (taskCreated != pdPASS) {
    Serial.println("FATAL: Failed to create backend task");
    while (true) delay(1000);
  }

  timerDisplay = millis();
  timerLastKxpaConnection = millis();
}

// -----------------------------------------------------------------------------------------
// BACKEND TASK (Core 0)
// -----------------------------------------------------------------------------------------
void backendTask(void* pvParameters) {
  (void)pvParameters;

  int currentBandIdx = 0;
  unsigned long lastPoll = 0;

  // Reusable String buffers to minimize heap fragmentation
  String p_bandName, p_power, p_temp, p_swr;
  String p_ant, p_mode, p_fault, p_volt;
  p_bandName.reserve(BAND_NAME_LEN);
  p_power.reserve(VALUE_LEN);
  p_temp.reserve(VALUE_LEN);
  p_swr.reserve(VALUE_LEN);
  p_ant.reserve(ANTENNA_LEN);
  p_mode.reserve(MODE_LEN);
  p_fault.reserve(FAULTS_LEN);
  p_volt.reserve(VALUE_LEN);

  while (true) {
    unsigned long now = millis();

    cat.update();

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

    bool justSwitched = false;
    if (manualReq) {
      kxpa.setBand(target);
      currentBandIdx = target;
      p_bandName = kxpa.getBandName(target);
      justSwitched = true;
    }

    // 2. Poll KXPA100 Status
    bool kxpaOk = kxpa.checkConnection();
    if (kxpaOk) {
      if (!justSwitched) {
        int newBand = kxpa.getBand();
        if (newBand >= MIN_POS && newBand <= MAX_POS) {
          currentBandIdx = newBand;
          p_bandName = kxpa.getBandName(currentBandIdx);
        }
      }

      p_power = kxpa.getPower();
      p_temp  = kxpa.getTemperature();
      p_swr   = kxpa.getSWR();
      p_ant   = kxpa.getAntenna();
      p_mode  = kxpa.getMode();
      p_fault = kxpa.getFaultCodes();
      p_volt  = kxpa.getVoltage();
    }

    // 3. Handle CAT Control (only if not processing a manual override)
    bool wifiOk = cat.isWifiConnected();
    bool catOk  = cat.isConnected();
    if (catOk && !manualReq) {
      String freqStr = cat.sendCommand(CAT_COMMAND);
      if (freqStr.length() > 0) {
        uint32_t freq = static_cast<uint32_t>(strtoul(freqStr.c_str(), nullptr, 10));
        int newIdx = kxpa.getBandIndexByFrequency(freq);

        if (newIdx >= MIN_POS && newIdx <= MAX_POS && newIdx != currentBandIdx) {
          kxpa.setBand(newIdx);
          currentBandIdx = newIdx;
          p_bandName = kxpa.getBandName(currentBandIdx);
        }
      }
    }

    // 4. Commit Updates to Shared State
    if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
      bool connChanged = (sharedState.kxpaConnected != kxpaOk) ||
                         (sharedState.catConnected  != catOk)  ||
                         (sharedState.wifiConnected != wifiOk);

      sharedState.wifiConnected = wifiOk;
      sharedState.kxpaConnected = kxpaOk;
      sharedState.catConnected  = catOk;

      if (connChanged) {
        sharedState.connVersion++;
      }

      if (kxpaOk) {
        bool dataChanged = false;

        if (!sharedState.manualChangeReq) {
          if (sharedState.bandIndex != currentBandIdx) {
            sharedState.bandIndex = currentBandIdx;
            dataChanged = true;
          }
          if (copyStringToBuffer(sharedState.bandName, BAND_NAME_LEN, p_bandName.c_str())) {
            dataChanged = true;
          }
        }

        if (copyStringToBuffer(sharedState.power,   VALUE_LEN,   p_power.c_str())) dataChanged = true;
        if (copyStringToBuffer(sharedState.temp,    VALUE_LEN,   p_temp.c_str()))  dataChanged = true;
        if (copyStringToBuffer(sharedState.swr,     VALUE_LEN,   p_swr.c_str()))   dataChanged = true;
        if (copyStringToBuffer(sharedState.antenna, ANTENNA_LEN, p_ant.c_str()))   dataChanged = true;
        if (copyStringToBuffer(sharedState.mode,    MODE_LEN,    p_mode.c_str()))  dataChanged = true;
        if (copyStringToBuffer(sharedState.faults,  FAULTS_LEN,  p_fault.c_str())) dataChanged = true;
        if (copyStringToBuffer(sharedState.voltage, VALUE_LEN,   p_volt.c_str()))  dataChanged = true;

        if (dataChanged) {
          sharedState.dataVersion++;
        }
      }

      xSemaphoreGive(dataMutex);
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// -----------------------------------------------------------------------------------------
// LOOP (Core 1)
// -----------------------------------------------------------------------------------------
void loop() {
  M5.update();
  unsigned long now = millis();

  // Retain last valid snapshot if mutex acquisition times out
  static SharedData localState;
  static uint32_t lastRenderedDataVersion = UINT32_MAX;
  static uint32_t lastRenderedConnVersion = UINT32_MAX;

  if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
    localState = sharedState;
    xSemaphoreGive(dataMutex);
  }

  // --- Power-Off Logic with Warning ---
  if (localState.kxpaConnected) {
    timerLastKxpaConnection = now;
    powerOffWarningShown = false;
  }

  unsigned long disconnectTime = now - timerLastKxpaConnection;

  if (disconnectTime > POWEROFF_WARNING_MS && !powerOffWarningShown) {
    ui.showPowerOffWarning();
    powerOffWarningShown = true;
  }

  if (disconnectTime > POWEROFF_TIMEOUT_MS) {
    if (M5.BtnA.isPressed() || M5.BtnB.isPressed() || M5.BtnC.isPressed()) {
      Serial.println("Power-off aborted by user");
      timerLastKxpaConnection = now;
      powerOffWarningShown = false;
    } else {
      Serial.println("KXPA timeout: Powering off.");
      ui.showPowerOffScreen();
      delay(1000);
      M5.Power.powerOff();
    }
  }

  // --- Sync & Manual Button Handling ---
  if (!uiUpdatingBand) {
    uiBandCounter = localState.bandIndex;
  }

  bool manualAction = false;
  if (!localState.catConnected) {
    // BtnA = Band - (Decrement)
    if (M5.BtnA.wasPressed()) {
      if (uiBandCounter < MAX_POS) uiBandCounter++;
      btnRepeatLastTime = now;
      btnRepeatInterval = BTN_REPEAT_DELAY_INITIAL_MS;
      manualAction = true;
    } else if (M5.BtnA.isPressed() && (now - btnRepeatLastTime >= btnRepeatInterval)) {
      if (uiBandCounter < MAX_POS) uiBandCounter++;
      btnRepeatLastTime = now;
      btnRepeatInterval = BTN_REPEAT_RATE_MS;
      manualAction = true;
    }

    // BtnC = Band + (Increment)
    if (M5.BtnC.wasPressed()) {
      if (uiBandCounter > MIN_POS) uiBandCounter--;
      btnRepeatLastTime = now;
      btnRepeatInterval = BTN_REPEAT_DELAY_INITIAL_MS;
      manualAction = true;
    } else if (M5.BtnC.isPressed() && (now - btnRepeatLastTime >= btnRepeatInterval)) {
      if (uiBandCounter > MIN_POS) uiBandCounter--;
      btnRepeatLastTime = now;
      btnRepeatInterval = BTN_REPEAT_RATE_MS;
      manualAction = true;
    }

    // BtnB = OK / Apply Band
    if (M5.BtnB.wasPressed()) {
      const char* targetName = kxpa.getBandName(uiBandCounter);
      if (xSemaphoreTake(dataMutex, SEMAPHORE_TIMEOUT_TICKS)) {
        sharedState.manualTargetBand = uiBandCounter;
        sharedState.manualChangeReq = true;
        sharedState.bandIndex = uiBandCounter;
        copyStringToBuffer(sharedState.bandName, BAND_NAME_LEN, targetName);
        sharedState.dataVersion++;
        localState = sharedState;
        xSemaphoreGive(dataMutex);
      }

      uiUpdatingBand = false;
      timerDisplay = 0;
    }
  }

  if (manualAction) {
    uiUpdatingBand = true;
    timerDisplay = 0;
  }

  // --- Display Update Logic (completely outside mutex) ---
  bool connChanged = (localState.connVersion != lastRenderedConnVersion);
  bool dataChanged = (localState.dataVersion != lastRenderedDataVersion);
  bool forceUpdate = (now - timerDisplay > DISPLAY_UPDATE_MS) || (timerDisplay == 0);

  if (forceUpdate || connChanged || dataChanged) {
    timerDisplay = now;

    if (connChanged || forceUpdate) {
      ui.updateConnectionUI(localState.wifiConnected,
                            localState.catConnected,
                            localState.kxpaConnected);
      lastRenderedConnVersion = localState.connVersion;
    }

    if (!localState.kxpaConnected) {
      return;
    }

    const char* dispBandName = uiUpdatingBand
      ? kxpa.getBandName(uiBandCounter)
      : localState.bandName;

    ui.drawLeftSprite(dispBandName, localState.power, localState.temp,
                      localState.swr, localState.catConnected, uiUpdatingBand);
    ui.drawRightSprite(localState.antenna, localState.mode,
                       localState.faults, localState.voltage);

    lastRenderedDataVersion = localState.dataVersion;
  }
}

// -----------------------------------------------------------------------------------------
// CONFIGURATION & HELPER FUNCTIONS
// -----------------------------------------------------------------------------------------

String promptForConfigValue(const String& prompt, const String& displayPrompt, bool allowEmpty) {
  while (true) {
    while (Serial.available()) {
      Serial.read();
    }

    Serial.println();
    Serial.println(prompt);
    Serial.print("> ");
    ui.showConfigScreen("CONFIG MODE", displayPrompt, "Type your response in the terminal and press Enter.");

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
    Serial.println();
    Serial.print("You entered: ");
    Serial.println(input);
    ui.showConfigScreen("CONFIG MODE", displayPrompt, "You entered: " + input);

    if (input.length() > 0 || allowEmpty) {
      return input;
    }

    Serial.println("Input cannot be empty. Please try again.");
    ui.showConfigScreen("CONFIG MODE", "Input cannot be empty.", displayPrompt);
    delay(500);
  }
}

void loadConfiguration() {
  prefs.begin("config", true);
  deviceConfig.ssid     = prefs.getString("ssid", "");
  deviceConfig.password = prefs.getString("password", "");
  deviceConfig.serverIP = prefs.getString("server", "");
  deviceConfig.port     = prefs.getUInt("port", 0);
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
}

void enterConfigMode() {
  Serial.println("Entering configuration mode.");
  ui.showConfigScreen("CONFIG MODE", "Entering configuration mode.", "Use the terminal to enter values.");
  delay(1000);

  deviceConfig.ssid     = promptForConfigValue("Enter WiFi SSID:", "WiFi SSID:");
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
    ui.showConfigScreen("CONFIG MODE", "Invalid port value.", "Enter a number between 1 and 65535.");
  }

  Serial.println("All configuration values received.");
  ui.showConfigScreen("CONFIG SAVED", "Configuration completed.", "Restarting normal operation...");
  delay(1500);
}

bool copyStringToBuffer(char* dest, size_t len, const char* src) {
  if (len == 0 || src == nullptr) {
    return false;
  }
  if (strcmp(dest, src) == 0) {
    return false;
  }
  strncpy(dest, src, len - 1);
  dest[len - 1] = '\0';
  return true;
}
