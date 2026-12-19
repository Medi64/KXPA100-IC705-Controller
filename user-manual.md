# KXPA100 Remote Control — User Manual

**Device:** M5Stack Core Remote Controller for Elecraft KXPA100 & ICOM IC-705  
**Author:** René Mederlet (HB9HGW)  

---

## 1. Introduction

The **KXPA100 Remote Control** provides a compact, easy-to-read interface for monitoring and controlling your **Elecraft KXPA100** amplifier using an **M5Stack Core**.

### Main Features
- **Live Amplifier Monitoring:** Displays Band, Forward Power, Temperature, SWR, Antenna, Operating Mode, Fault Codes, and Supply Voltage.
- **Automatic Band Tracking (CAT Mode):** Connects over WiFi to your IC-705 CAT server and automatically switches the KXPA100 band and antenna as you tune.
- **Manual Band Control:** When CAT is not connected, you can select bands directly using the three buttons on the M5Stack.
- **Automatic Safety Power-Off:** Automatically turns off the M5Stack if the KXPA100 is powered off or disconnected for 30 seconds.

---

## 2. Getting Started

### What You Need
- M5Stack Core flashed with the KXPA100 Remote Control firmware
- Serial interface cable connecting the M5Stack (`GPIO 16/17`, inverted 38400 baud) to the Elecraft KXPA100
- *(Optional)* WiFi network and a CAT server connected to your ICOM IC-705 (for automatic band tracking)
- USB-C cable and a computer with a serial terminal (for initial setup)

### Powering On
1. Connect the M5Stack to your KXPA100 amplifier.
2. Turn on the KXPA100 and the M5Stack.
3. The M5Stack will display **`Booting...`** and search for the KXPA100 for up to 5 seconds.
   - When detected, the amplifier is automatically set to **20m** and **Manual** mode.
   - If the amplifier is not yet powered on, the M5Stack will continue retrying in the background.

---

## 3. Initial Configuration (WiFi & CAT Server)

On first boot—or whenever no valid configuration is stored—the device automatically enters **CONFIG MODE**.

### How to Re-Enter Config Mode Anytime
Hold down the **Left (`BtnA`)** and **Right (`BtnC`)** buttons simultaneously while powering on or resetting the M5Stack.

### Configuration Steps
1. Connect the M5Stack to your computer via USB.
2. Open a serial terminal (e.g., PuTTY, CoolTerm, or PlatformIO Serial Monitor) at **115200 baud**.
3. Follow the on-screen and terminal prompts to enter:
   - **WiFi SSID:** Your wireless network name.
   - **WiFi Password:** Your wireless password (press Enter to leave blank for open networks).
   - **CAT Server IP Address:** The IP address of your IC-705 CAT server.
   - **CAT Server Port:** The TCP port number (`1`–`65535`).
4. Once all values are entered, the M5Stack displays **`CONFIG SAVED`** and starts normal operation.

---

## 4. Understanding the Display

The screen is divided into four areas:

```text
+------------------------------------------+
|         TOP STATUS BAR (Color)           |
+--------------------+---------------------+
|   BAND (e.g. 20m)  |   ANT1 / ANT2       |
|   Power     100    |   Manual / Auto     |
|   Temp.      38    |   Faults / OK       |
|   SWR       1.2    |   Supply 13.8V      |
+--------------------+---------------------+
|   Band -     |     OK     |     Band +   |
+------------------------------------------+
```

### Top Status Bar
| Color | Message | Meaning |
| :--- | :--- | :--- |
| **Green** | `KXPA OK \| CAT OK` | Amplifier connected and automatic CAT tracking is active. |
| **Blue** | `KXPA OK \| WIFI OK` | Amplifier connected; WiFi is up, waiting for CAT server. |
| **Blue** | `KXPA OK \| NO WIFI` | Amplifier connected; operating locally without WiFi. |
| **Red** | `KXPA OFFLINE \| WIFI OK` | Amplifier not responding (WiFi is connected). |
| **Red** | `KXPA OFFLINE \| NO WIFI` | Amplifier not responding (WiFi is not connected). |

### Telemetry Panels
- **Left Panel:** Active Band, Forward Power (W), Amplifier Temperature (°C), and SWR.
- **Right Panel:** Active Antenna (`ANT1` or `ANT2`), Amplifier Mode (`Bypass`, `Manual`, `Automatic`), Fault Status (`OK` or fault code), and Supply Voltage (V).
- If a reading cannot be retrieved from the amplifier, **`ERR`** or **`?`** is displayed.

---

## 5. Operating Modes

### Automatic CAT Mode (Green Bar)
When connected to the IC-705 CAT server:
- The top and bottom bars turn **Green**.
- As you change frequency on your IC-705, the M5Stack automatically switches the KXPA100 to the matching band and antenna.
- Manual band buttons are locked to prevent conflicts with CAT control.

### Manual Mode (Blue Bar)
When CAT is disconnected and the KXPA100 is online:
- The bottom bar turns **Blue** and displays the button labels: **`Band -`**, **`OK`**, and **`Band +`**.
- **Left Button (`BtnA` / `Band -`):** Step down to a lower band. Hold to scroll continuously.
- **Right Button (`BtnC` / `Band +`):** Step up to a higher band. Hold to scroll continuously.
- While selecting a new band, the band name turns **Red** to indicate an unconfirmed change.
- **Center Button (`BtnB` / `OK`):** Sends the selected band and antenna command to the KXPA100. The band name returns to dark grey once applied.

---

## 6. Supported Bands & Antenna Selection

When switching bands (manually or via CAT), the controller automatically selects the configured antenna port on the KXPA100:

| Band | Frequency Range | Antenna |
| :--- | :--- | :--- |
| **160m** | 1.800 – 2.000 MHz | ANT1 |
| **80m** | 3.500 – 3.800 MHz | ANT1 |
| **60m** | 5.3515 – 5.3665 MHz | ANT1 |
| **40m** | 7.000 – 7.200 MHz | ANT1 |
| **30m** | 10.100 – 10.150 MHz | ANT1 |
| **20m** | 14.000 – 14.350 MHz | ANT1 |
| **17m** | 18.068 – 18.168 MHz | ANT1 |
| **15m** | 21.000 – 21.450 MHz | ANT1 |
| **12m** | 24.890 – 24.990 MHz | ANT1 |
| **10m** | 28.000 – 29.700 MHz | ANT1 |
| **6m** | 50.000 – 52.000 MHz | ANT2 |

---

## 7. Automatic Power-Off

To save battery when you shut down your station:
1. If the KXPA100 is disconnected or turned off for **25 seconds**, a red warning banner appears:
   > **KXPA DISCONNECTED — Press any button to abort shutdown**
2. If no button is pressed within the next 5 seconds (**30 seconds total**), the M5Stack displays **`Powering Off...`** and shuts down automatically.
3. Pressing any button (`BtnA`, `BtnB`, or `BtnC`) during the warning cancels the shutdown and resets the 30-second timer.

---

## 8. Troubleshooting

- **`KXPA OFFLINE` stays on screen:** Verify the KXPA100 is powered on and the serial cable is securely connected.
- **Buttons don't change the band:** Check the top bar. If it is **Green (`CAT OK`)**, automatic CAT control is active and manual buttons are disabled.
- **Cannot connect to WiFi or CAT server:** Hold `BtnA + BtnC` while powering on to re-enter **CONFIG MODE** and verify your WiFi credentials, server IP, and port.
- **Telemetry shows `ERR`:** Indicates a temporary serial read error or timeout from the amplifier. If persistent, check the serial cable connection.