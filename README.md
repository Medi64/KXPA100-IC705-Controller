# KXPA100 Remote Control — Software Maintenance Documentation

**Project:** KXPA100 Remote Control via IC-705 & M5Stack  
**Author:** René Mederlet (HB9HGW)  
**Target Hardware:** M5Stack Core (ESP32)  
**Framework:** Arduino-ESP32 (Core 3.x) / FreeRTOS / M5Unified  

---

## Hardware

![Interface Circuit](Pictures/picture_1_600x800.jpg)
![Device Detail 1](Pictures/picture_2_600x800.jpg)
![Device Detail 2](Pictures/picture_3_600x800.jpg)

---

## 1. System Overview

This firmware turns an M5Stack Core into a compact remote control and telemetry unit for an **Elecraft KXPA100** amplifier, with optional wireless **CAT (Computer Aided Transceiver)** frequency tracking for an **ICOM IC-705** transceiver.

### Key Capabilities
- **Amplifier Telemetry:** Polls and displays Band, Forward Power, Temperature, SWR, Active Antenna, Operating Mode, Fault Codes, and Supply Voltage.
- **Dual Control Modes:**
  - **CAT Mode:** Automatically switches the KXPA100 band and antenna based on the IC-705's frequency over WiFi/TCP.
  - **Manual Mode:** Allows local band selection via the M5Stack physical buttons (`BtnA`, `BtnB`, `BtnC`) when CAT is disconnected.
- **Persistent Configuration:** Stores WiFi and CAT server credentials in ESP32 Non-Volatile Storage (NVS) via `Preferences`, configurable over USB Serial.
- **Safety Auto Power-Off:** Automatically powers down the M5Stack after 30 seconds of lost KXPA100 communication (with a 5-second warning banner and button-abort capability).

---

## 2. Software Architecture

The firmware uses a **dual-core FreeRTOS architecture** to keep the user interface responsive regardless of serial or network latency.

```text
+-----------------------------------+       +-----------------------------------+
|         CORE 1: UI Loop           |       |       CORE 0: backendTask         |
|          (main.cpp:loop)          |       |      (main.cpp:backendTask)       |
+-----------------------------------+       +-----------------------------------+
| - Polls M5 buttons (BtnA/B/C)     |       | - Runs CatWifiClient::update()    |
| - Snapshots SharedData (mutex)    | <---> | - Applies manual band requests    |
| - Renders DisplayUI sprites (SPI) | Mutex | - Polls KXPA100 over Serial2      |
| - Manages 30s auto power-off      |       | - Queries IC-705 CAT over TCP     |
+-----------------------------------+       | - Commits telemetry to SharedData |
                                            +-----------------------------------+
```

### Inter-Task Synchronization
- **Mutex (`dataMutex`):** A FreeRTOS mutex protects all reads and writes to the global `SharedData sharedState` struct (`MUTEX_TIMEOUT_MS = 50`).
- **Lock-Free Rendering:** `loop()` copies `sharedState` into a `static SharedData localState` snapshot inside the mutex, then releases the mutex immediately before performing any SPI display drawing. If a mutex acquisition times out, `localState` retains the last valid snapshot to prevent UI flicker or false offline triggers.
- **Monotonic Version Counters:** `SharedData` uses `dataVersion` and `connVersion` (`uint32_t`) instead of per-field dirty flags. `loop()` compares these against `lastRenderedDataVersion` and `lastRenderedConnVersion` to trigger redraws only when state changes (or every `DISPLAY_UPDATE_MS = 500` ms).
- **Fixed-Size Buffers:** All strings in `SharedData` are fixed-size `char[]` arrays (`BAND_NAME_LEN`, `VALUE_LEN`, etc.) to avoid cross-core heap allocation and fragmentation.

---

## 3. Hardware & Pin Configuration

| Interface | Parameter | Value | Notes |
| :--- | :--- | :--- | :--- |
| **KXPA100 UART** | Port | `Serial2` | `HardwareSerial` |
| | RX Pin | GPIO `16` | M5Stack Core UART2 RX |
| | TX Pin | GPIO `17` | M5Stack Core UART2 TX |
| | Baud Rate | `38400` | `SERIAL_8N1` |
| | Logic Inversion | `true` | Inverted RX/TX for direct KXPA100 interface |
| **Debug Console** | Port / Baud | `Serial` / `115200` | USB-Serial for logs and Config Mode |
| **Buttons** | `BtnA` (Left) | `Band -` | Decrement band (Hold `BtnA + BtnC` at boot for Config Mode) |
| | `BtnB` (Center) | `OK` | Apply selected band |
| | `BtnC` (Right) | `Band +` | Increment band |

---

## 4. Module & File Reference

### 4.1 `main.cpp`
Orchestrates startup, FreeRTOS task creation, configuration mode, button handling, and power management.

#### Key Timing & Control Constants
| Constant | Value | Purpose |
| :--- | :--- | :--- |
| `BACKEND_POLL_MS` | `200 ms` | Interval between KXPA100/CAT polling cycles |
| `DISPLAY_UPDATE_MS` | `500 ms` | Periodic forced display refresh interval |
| `CAT_TIMEOUT_MS` | `1000 ms` | Max TCP wait time for a CAT frequency response |
| `POWEROFF_WARNING_MS` | `25000 ms` | Disconnect duration before showing shutdown warning |
| `POWEROFF_TIMEOUT_MS` | `30000 ms` | Disconnect duration before calling `M5.Power.powerOff()` |
| `BTN_REPEAT_DELAY_INITIAL_MS` | `400 ms` | Initial hold delay before button auto-repeat |
| `BTN_REPEAT_RATE_MS` | `150 ms` | Repeat interval while holding `BtnA` or `BtnC` |

#### Startup Sequence (`setup()`)
1. Initializes `M5Unified`, `M5.Power`, `Serial`, and displays `"Booting..."`.
2. Creates `dataMutex` (halts on failure).
3. Loads `DeviceConfig` from NVS. Enters interactive serial **Config Mode** if config is invalid or if `BtnA + BtnC` are held during boot.
4. Initializes `KXPA100Controller`, `CatWifiClient`, and `DisplayUI`.
5. Waits up to 5 seconds for KXPA100 response. If detected, sets initial band to **20m** (`setBand(5)`) and mode to **Manual** (`^MDM;`).
6. Spawns `backendTask` pinned to **Core 0** with an 8192-byte stack and priority `1`.

---

### 4.2 `KXPA100Controller.h` / `KXPA100Controller.cpp`
Encapsulates the Elecraft KXPA100 serial protocol, command retries, and response parsing.

#### Supported Commands & Scaling
All numeric telemetry getters delegate to the private helper `getScaledValue(cmd, prefix, divisor, minVal, maxVal, decimals, emptyFallback)`:

| Method | Command | Prefix | Divisor | Valid Range | Format | Empty/Error Return |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `checkConnection()` | `^I;` | `^IKXPA100` | — | Exact match | `bool` | `false` |
| `getSWR()` | `^SW;` | `^SW` | `10.0` | `1.0` – `99.9` | 1 decimal | `"ERR"` |
| `getPower()` | `^PF;` | `^PF` | `10.0` | `0.0` – `150.0` | 0 decimals | `"ERR"` |
| `getTemperature()` | `^TM;` | `^TM` | `10.0` | `-40.0` – `100.0` | 0 decimals | `"ERR"` |
| `getVoltage()` | `^SV;` | `^SV` | `1000.0` | `0.0` – `20.0` | 1 decimal | `"ERR"` |
| `getAntenna()` | `^AN;` | `^AN` | — | Normalized to `ANT1`/`ANT2` | `String` | `"?"` |
| `getMode()` | `^MD;` | `^MDB/M/A` | — | `Bypass`/`Manual`/`Automatic` | `String` | `"Unknown"` |
| `getFaultCodes()` | `^FL;` | `^FL` | — | Empty payload → `"OK"` | `String` | `"?"` |
| `getBand()` | `^BN;` | `^BN` | — | `0` – `10` | `int` | `-1` |

#### Band & Antenna Table (`_bandTable`)
| Index | Band | Frequency Range (Hz) | Band Cmd | Antenna Cmd |
| :--- | :--- | :--- | :--- | :--- |
| `0` | 160m | 1,800,000 – 2,000,000 | `^BN00;` | `^AN1;` |
| `1` | 80m | 3,500,000 – 3,800,000 | `^BN01;` | `^AN1;` |
| `2` | 60m | 5,351,500 – 5,366,500 | `^BN02;` | `^AN1;` |
| `3` | 40m | 7,000,000 – 7,200,000 | `^BN03;` | `^AN1;` |
| `4` | 30m | 10,100,000 – 10,150,000 | `^BN04;` | `^AN1;` |
| `5` | 20m | 14,000,000 – 14,350,000 | `^BN05;` | `^AN1;` |
| `6` | 17m | 18,068,000 – 18,168,000 | `^BN06;` | `^AN1;` |
| `7` | 15m | 21,000,000 – 21,450,000 | `^BN07;` | `^AN1;` |
| `8` | 12m | 24,890,000 – 24,990,000 | `^BN08;` | `^AN1;` |
| `9` | 10m | 28,000,000 – 29,700,000 | `^BN09;` | `^AN1;` |
| `10` | 6m | 50,000,000 – 52,000,000 | `^BN10;` | `^AN2;` |

- **`setBand(int idx)`:** Sends `bandCmd` and `antennaCmd` separated by `DELAY_COMM_MS` (20 ms), then verifies with `getBand()`. Retries up to `MAX_RETRIES = 3` times with a 50 ms delay between attempts.

---

### 4.3 `CatWifiClient.h`
Manages WiFi station connectivity and the TCP client connection to the IC-705 CAT server (e.g., `rigctld` / wfview / custom CAT bridge responding to `"f\n"` with frequency in Hz).

#### State Machine & Thread Safety
- `_socketState` is a `std::atomic<SocketState>` (`DISCONNECTED`, `READY_TO_CONNECT`, `CONNECTED`) because `WiFi.onEvent` callbacks execute in the ESP32 system event task while `update()` runs on Core 0 (`backendTask`).
- **WiFi Reconnection:** Uses `WiFi.setAutoReconnect(true)` rather than calling `WiFi.begin()` inside the disconnect callback.
- **TCP Reconnection Backoff:** Uses exponential backoff starting at `INITIAL_BACKOFF_MS = 500` ms (`500ms, 1s, 2s, 4s, 8s, 16s`) capped at `MAX_BACKOFF_MS = 30000` ms.
- **Command Framing (`sendCommand`):** Flushes stale RX bytes, sets `_socket.setTimeout(_timeout)`, sends the command, and reads until `'\n'` via `_socket.readStringUntil('\n')` to handle fragmented TCP packets reliably.

---

### 4.4 `ui.h` / `ui.cpp`
Encapsulates all M5Stack LCD rendering inside the `DisplayUI` class using 8-bit `M5Canvas` sprites to eliminate flicker.

#### Screen Layout (320 × 240 px)
| Sprite | Dimensions | Position (x, y) | Content |
| :--- | :--- | :--- | :--- |
| `_img0` | 320 × 30 | `(0, 0)` | Top status bar (Red = KXPA Offline, Blue = KXPA OK, Green = CAT OK) |
| `_img1` | 160 × 180 | `(0, 30)` | Left telemetry: Band (red when manually editing), Power, Temp, SWR |
| `_img1a` | 160 × 180 | `(160, 30)` | Right telemetry: Antenna (`ANT1`/`ANT2`), Mode, Faults, Supply Voltage |
| `_img2` | 320 × 30 | `(0, 211)` | Bottom bar: `Band - \| OK \| Band +` (Manual mode) or solid green (CAT mode) |

---

### 4.5 `network_config.h`
Defines `struct DeviceConfig` (`ssid`, `password`, `serverIP`, `port`) and `valid()`, which requires non-empty `ssid`, non-empty `serverIP`, and `port > 0`.

Stored in ESP32 NVS under namespace `"config"` with keys: `"ssid"`, `"password"`, `"server"`, `"port"`, `"configured"`.

---

## 5. Maintenance & Modification Guide

### Adding or Modifying Bands
1. Update `KXPA100Controller::_bandTable` in `KXPA100Controller.cpp`.
2. Update `MAX_POS` in `main.cpp` to match `(_bandCount - 1)`.
3. Verify the startup default band index in `setup()` (`kxpa.setBand(5)` = 20m).

### Changing Antenna Assignments
Edit the `antennaCmd` column (`"^AN1;"` or `"^AN2;"`) for the desired band in `KXPA100Controller::_bandTable`.

### Adjusting CAT Polling or Timeouts
- `CAT_TIMEOUT_MS` in `main.cpp` (default `1000` ms): Keep this well below `POWEROFF_WARNING_MS` (25 s). Because `sendCommand()` blocks `backendTask`, a high timeout will delay KXPA100 polling if the CAT server hangs.
- `BACKEND_POLL_MS` in `main.cpp` (default `200` ms): Controls both KXPA100 telemetry refresh rate and CAT frequency tracking responsiveness.

### Compiler & Framework Notes (ESP32 Arduino Core 3.x)
- `String(float, unsigned int)` requires the decimal-places argument to be `unsigned int` (not `uint8_t`) to avoid overload ambiguity with `String(int, unsigned char base)`. This is already enforced in `KXPA100Controller::getScaledValue()`.
- All `millis()` timers use unsigned subtraction (`now - lastTime >= interval`) to remain safe across the 49.7-day 32-bit rollover.

---

## 6. Troubleshooting Guide

| Symptom | Likely Cause | Diagnostic / Resolution |
| :--- | :--- | :--- |
| **`KXPA OFFLINE` on top bar** | Serial2 wiring, baud mismatch, or amplifier powered off | Check GPIO 16/17, verify `INVERTED = true` and `38400` baud, inspect USB Serial (`115200`) for `"KXPA100 connection check failed"`. |
| **Telemetry displays `ERR`** | Serial timeout, corrupted frame, or out-of-range reading | Check USB Serial logs for `"Invalid response prefix"`, `"Unable to parse"`, or `"Out-of-range value"`. |
| **CAT never connects (`WIFI OK` only)** | Wrong CAT server IP/port, firewall, or server not running | Boot while holding `BtnA + BtnC` to re-enter Config Mode over USB Serial. Verify server responds to `"f\n"` with frequency in Hz. |
| **Manual buttons do not respond** | CAT mode is active | Manual band buttons are intentionally locked while `catConnected == true`. Disconnect CAT server to use manual controls. |
| **Device powers off after 30s** | KXPA100 unreachable for >30 seconds | Expected safety behavior. Press any button during the 25s–30s warning banner to abort shutdown and reset the timer. |
| **Stuck in Config Mode on boot** | NVS empty/corrupted or `BtnA`/`BtnC` stuck | Connect USB Serial at `115200` baud and complete the interactive prompts to save valid configuration. |