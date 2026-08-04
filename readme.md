# KXPA100 Remote Control - Software Architecture

## Overview
This project runs on an ESP32-based M5Stack and controls an Elecraft KXPA100 amplifier from an IC-705 transceiver. It uses a dual-core design:
- Core 1 handles the user interface and button input.
- Core 0 handles WiFi/CAT and KXPA100 serial communication.

## Architecture

```
          +--------------------------+
          |      Core 1 - UI Task    |
          |  - Button handling       |
          |  - Display rendering     |
          |  - Power-off watchdog    |
          +-----------+--------------+
                      |
                      | shared state + mutex
                      |
          +-----------v--------------+
          |      Core 0 - Backend    |
          |  - WiFi/CAT client       |
          |  - KXPA100 serial driver |
          |  - Band decision logic   |
          +-----------+--------------+
                      |
         +------------+-------------+
         |                          |
+--------v-------+          +-------v--------+
|  KXPA100 Amp   |          | CAT Server /   |
|  Serial UART   |          | IC-705 via WiFi|
+----------------+          +----------------+
```

## Main Components

- `src/main.cpp`
  - `setup()` initializes M5Stack hardware, serial, WiFi, sprites, and starts the backend FreeRTOS task.
  - `loop()` runs on Core 1 and updates the UI, reads button input, and applies power-off logic.
  - `backendTask()` runs on Core 0, polls the amplifier, reads CAT frequency, and updates shared state.

- `src/KXPA100Controller.h/.cpp`
  - Encapsulates KXPA100 command handling over `HardwareSerial`.
  - Provides `checkConnection()`, `getBand()`, `setBand()`, `getPower()`, `getSWR()`, `getTemperature()`, `getVoltage()`, `getAntenna()`, `getMode()`, and `getFaultCodes()`.
  - Includes band lookup and validation logic.

- `src/CatWifiClient.h`
  - Manages WiFi station connection and TCP socket to the CAT server.
  - Implements a non-blocking state machine in `update()`.
  - Provides `isConnected()`, `isWifiConnected()`, and `sendCommand()` for CAT queries.

- `src/ui.h/.cpp`
  - Defines display layout constants and drawing helpers.
  - Renders status bar, connection indicators, and amplifier values using M5 canvas sprites.

## Shared State

A mutex-protected `SharedData` structure carries:
- amplifier values: band, power, temperature, SWR, antenna, mode, faults, voltage
- connection flags: WiFi, CAT, KXPA
- manual band request fields
- dirty flags for optimized redraws

The backend writes state changes and sets dirty flags. The UI reads the state periodically and redraws only what changed.

## Libraries Used

- `M5Unified.h` — M5Stack display and button support.
- `WiFi.h` — ESP32 WiFi station and event support.
- `HardwareSerial` — serial communication with the KXPA100.
- `FreeRTOS` primitives (`xTaskCreatePinnedToCore`, `xSemaphoreCreateMutex`, `xSemaphoreTake`, `xSemaphoreGive`) — task and mutex management.

## Key Functions

- `KXPA100Controller::txRx()` — send a command and read the response until `;`.
- `KXPA100Controller::normalizeResponse()` — trim and normalize serial responses.
- `KXPA100Controller::getBandIndexByFrequency()` — map CAT frequency to a band index.
- `CatWifiClient::update()` — progress WiFi/socket connection state without blocking.
- `CatWifiClient::sendCommand()` — send CAT command and wait for the TCP response.
- `updateConnectionUI()` — refresh top status bar and bottom menu based on connection state.
- `drawLeftSprite()` / `drawRightSprite()` — render amplifier measurements on the display.

## Helper Functions

- `copyStringToBuffer()` — safely copy a String or C string into a fixed-size buffer and only mark the value dirty if it actually changed.
- `stringChanged()` — compare two C strings to detect updates before redrawing.
- `normalizeResponse()` / `stripPrefix()` — clean serial replies and strip KXPA command prefixes like `^SW` or `^PF`.
- `parseInt()` / `parseFloat()` — parse response values with error handling to avoid invalid numeric data.
- `normalizeAntenna()` — normalize the amplifier antenna response into `ANT1` / `ANT2` display values.
- `showPowerOffWarning()` — display the shutdown warning screen when the amplifier is disconnected.

## Behavior Summary

- When CAT is connected, the backend automatically reads the transceiver frequency and switches the amplifier band.
- When CAT is unavailable, the user may manually change bands with buttons.
- The UI shows connection state, amplifier status, and a power-off warning if the amplifier disconnects.
- If the KXPA remains disconnected for 30 seconds, the device powers off automatically unless a button aborts the shutdown.
- The backend polls the amplifier every 200ms and updates the UI only when data changes.

## Notes

- Fixed-size C strings are used in shared state to minimize heap fragmentation on embedded hardware.
- Manual control is intentionally disabled while CAT mode is active to preserve automatic band switching.
