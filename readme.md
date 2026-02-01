# KXPA100 Remote Control (Multicore Edition)

**Version:** 1.2  
**Date:** 15.08.2025  
**Author:** René Mederlet, HB9HGW  
**Platform:** M5Stack (ESP32)

## 📖 Overview

This project provides a robust remote control interface for the **Elecraft KXPA100** HF linear amplifier, designed specifically for use with the **ICOM IC-705** transceiver. 

Since the IC-705 does not natively communicate with the KXPA100, this software turns an M5Stack unit into an intelligent bridge controller. It fetches frequency data from the radio via WiFi (using Hamlib/rigctld) and automatically commands the amplifier to switch bands via Serial. It also acts as a telemetry display and allows for manual manual band switching.

## ✨ Key Features (v1.2)

* **Multicore Architecture:** * **Core 0 (Backend):** Handles heavy lifting—WiFi connection, CAT (Hamlib) polling, and KXPA100 Serial communication.
    * **Core 1 (UI):** Dedicated to the display and button inputs. This ensures the interface never freezes or lags, even if the network is unstable.
* **Thread Safety:** Uses FreeRTOS Mutexes to safely exchange data between the radio backend and the UI.
* **Optimistic UI:** Instant display feedback during manual band changes (eliminates "ghosting" of old values).
* **Auto-Sleep:** Smart power-off logic turns the M5Stack off if the KXPA100 is disconnected or unresponsive for 30 seconds.
* **Dual Modes:** * **Automatic:** Follows the IC-705 frequency.
    * **Manual:** Allows band selection via physical buttons when CAT is unavailable.

## 🛠 Hardware Requirements

1.  **MCU:** M5Stack Core (Basic, Gray, or Fire).
2.  **Amplifier:** Elecraft KXPA100 (with Serial Adapter cable).
3.  **Transceiver:** ICOM IC-705.
4.  **Host Computer:** Raspberry Pi or PC running `rigctld` (Hamlib) connected to the IC-705. In my case it is SDR-Control. I also tested the setup with wfview - works just fine.

### Wiring (M5Stack to KXPA100)

Connection is made via UART (Serial 2). Ensure TX and RX are crossed.

| M5Stack Pin | KXPA100 Pin | Description |
| :--- | :--- | :--- |
| **GPIO 16** | TX | M5 RX receives data from KXPA TX |
| **GPIO 17** | RX | M5 TX sends commands to KXPA RX |
| **GND** | GND | Common Ground |

## ⚙️ Configuration

### 1. Wifi Credentials (`Secrets.h`)
You must create a file named `Secrets.h` in the `src/` directory (next to `main.cpp`). This file is excluded from version control for security.

**Content of `Secrets.h`:**
Please update the following data for WiFi and CAT-Server connection

// WLAN-Zugangsdaten
const char* ssid     = "*******";
const char* password = "*******";

// CAT-Server-Config
const char* CAT_SERVER   = "xxx.xxx.xxx.xxx";
const uint16_t RIGCTLD_PORT = xxxx;
