# KXPA100 Remote Control via IC-705 & M5Stack Core

![Architecture](6c4a87f7df.png)

## Overview
This project enables remote control of the Elecraft KXPA100 HF amplifier using an M5Stack Core (ESP32) and an ICOM IC-705 transceiver. Band switching is performed automatically by reading the current frequency of the IC-705 through a CAT server (e.g., wfview or SDR-Control). Manual band selection is also possible using the three buttons on the M5Stack Core.

## Features
- **Automatic Band Switching**: Reads frequency from IC-705 via CAT server and sets the KXPA100 band and antenna.
- **Manual Band Selection**: Use M5Stack buttons for band selection when CAT is unavailable.
- **Telemetry Display**: Shows band, power, temperature, SWR, mode, fault codes, antenna, and supply voltage.
- **Power Management**: Device powers off after 30 seconds of inactivity.
- **Robust Connectivity**: Handles WiFi and CAT server reconnections automatically.
- **Configurable Band Table**: Supports all major HF bands and 6m.

## Architecture
```
M5Stack Core (ESP32) <--> CAT Server (wfview / SDR-Control)
       | Serial2 (inverted)
       v
   Elecraft KXPA100
```

## Main Components
### 1. KXPA100Controller
Handles serial communication with KXPA100. Provides band table, status queries, and band switching.
Key methods:
- `begin()`, `checkConnection()`
- `getSWR()`, `getPower()`, `getTemperature()`, `getMode()`, `getVoltage()`, `getFaultCodes()`, `getAntenna()`
- `getBand()`, `getBandName(idx)`, `getAntennaCmd(idx)`, `getBandIndexByFrequency(freq)`, `setBand(idx)`

### 2. CatWifiClient
Manages WiFi and TCP socket to CAT server. Handles connection events and exponential backoff.
Key methods:
- `begin()`, `isConnected()`, `reconnect()`, `sendCommand(command)`

### 3. main.cpp
Initializes hardware, UI, and control logic. Handles CAT and manual modes. Manages display updates and button handling.

## Band Table
| Index | Band | Range (Hz)           | Commands           |
|-------|------|----------------------|--------------------|
| 0     | 160m | 1,800,000–2,000,000 | ^BN00; ^AN1;      |
| 1     | 80m  | 3,500,000–3,800,000 | ^BN01; ^AN1;      |
| 2     | 60m  | 5,351,500–5,366,500 | ^BN02; ^AN1;      |
| 3     | 40m  | 7,000,000–7,200,000 | ^BN03; ^AN1;      |
| 4     | 30m  | 10,100,000–10,150,000| ^BN04; ^AN1;      |
| 5     | 20m  | 14,000,000–14,350,000| ^BN05; ^AN1;      |
| 6     | 17m  | 18,068,000–18,168,000| ^BN06; ^AN1;      |
| 7     | 15m  | 21,000,000–21,450,000| ^BN07; ^AN1;      |
| 8     | 12m  | 24,890,000–24,990,000| ^BN08; ^AN1;      |
| 9     | 10m  | 28,000,000–29,700,000| ^BN09; ^AN1;      |
| 10    | 6m   | 50,000,000–52,000,000| ^BN10; ^AN2;      |

## Setup & Configuration
### Hardware
- M5Stack Core (ESP32)
- Elecraft KXPA100 (Serial2, inverted logic: RX=16, TX=17)
- ICOM IC-705 (frequency data via CAT server)
- CAT Server (wfview, SDR-Control, etc.)

### Software
- Install Arduino IDE (or PlatformIO) and ESP32 board support.
- Install M5Unified library.
- Create `Secrets.h`:
```cpp
#pragma once
const char* ssid = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";
```
- Configure CAT server IP/port in `main.cpp`:
```cpp
const char* CAT_SERVER = "192.168.188.33";
const int CAT_PORT = 2020;
```

### Build & Flash
- Open project in Arduino IDE.
- Select board: M5Stack Core (ESP32).
- Compile and upload.

## Runtime Behavior
- On boot, initializes hardware and UI.
- Checks KXPA100 connection, sets initial band to 20m.
- In CAT mode, automatically switches band based on IC-705 frequency.
- In manual mode, user selects band with buttons.
- UI updates every 500 ms.
- Powers off after 30 seconds of inactivity if KXPA100 is not connected.

## Error Handling
- Automatic reconnection for WiFi and CAT server.
- Status line indicates connection issues.
- PowerOff timer for inactivity.

## Extensibility
- Add direct frequency mode (^MT command) if desired.
- Map fault codes to human-readable messages.
- Persist settings in NVS.
- Localize UI strings.
- Customize antenna logic per station.

## Version History
- v1.0.7.1: PowerOff after inactivity, architecture header.
- v1.0.8: Improved button handling, WiFi/CAT timeouts, debug output.
- v1.0.9: Shorter button delay, better CAT timeout handling.
- v1.1.0: Wait for KXPA100 boot, timeout for connection check, Secrets.h for credentials.
- v1.1.1: Status/menu colors, improved comments.

## License
MIT

---
For questions or contributions, contact:
René Mederlet, HB9HGW
