# KXPA100 Band Switch Remote Control

## Introduction and Purpose

This firmware provides a **compact remote control interface** for the **Elecraft KXPA100** linear amplifier using an **M5 Stack Core ESP32** device. It seamlessly integrates with the **ICOM IC-705** transceiver for wireless band control and monitoring.

### Key Features
- **Manual Band Control**: Select bands locally using physical buttons
- **CAT Integration**: Automatic band switching synchronized with IC-705 frequency changes
- **Real-time Status Monitoring**: Display power output, temperature, SWR, antenna selection, mode, and fault codes
- **Safety Features**: Auto power-off if amplifier connection is lost for 30 seconds
- **Easy Configuration**: Terminal-based setup via USB serial port
- **Dual-Core Architecture**: Responsive UI on Core 1, reliable backend communication on Core 0

### Products Involved
- **ICOM IC-705** (CAT transceiver)
- **Elecraft KXPA100** (Linear amplifier)
- **M5 Stack Core** (ESP32-based control unit)

---

## Architecture

This firmware is built on a **multi-tasking architecture** that runs on the ESP32's dual cores:

### Core 1 - UI Task (User Interface & Input)
- Handles button inputs and display updates
- Keeps the user interface responsive regardless of backend communication load
- Manages local band selection logic and visual feedback
- Detects connection status (WiFi, CAT, KXPA100)
- Implements auto power-off with visual warning

### Core 0 - Backend Task (Communication & Control)
- Manages WiFi connectivity
- Communicates with IC-705 via CAT protocol over WiFi
- Polls KXPA100 amplifier status via serial connection (38400 baud, inverted logic)
- Applies band changes from manual input or CAT commands
- Monitors amplifier health and connection status

### Synchronization
- Shared state is protected by a **mutex** to prevent concurrent access issues
- Dirty flags optimize display updates by only redrawing changed values
- Non-blocking communication ensures neither core gets blocked waiting for responses

### Communication Interfaces
- **Serial (UART2)**: Connected to KXPA100 amplifier (38400 baud, inverted)
  - RX: GPIO 16
  - TX: GPIO 17
- **WiFi (802.11b/g/n)**: Connects to CAT server for IC-705 integration
- **USB Serial (Debug)**: Configuration via terminal (115200 baud)

---

## Main Software Building Blocks

### 1. **KXPA100Controller** (`src/KXPA100Controller.h/cpp`)
Manages all communication with the Elecraft KXPA100 amplifier via serial connection.

**Key Methods:**
- `begin()` - Initialize serial communication
- `checkConnection()` - Verify amplifier is responding
- `getBand()` / `setBand(idx)` - Get or change the current band
- `getPower()`, `getTemperature()`, `getSWR()` - Read amplifier metrics
- `getAntenna()`, `getMode()`, `getFaultCodes()` - Get status information
- `getBandIndexByFrequency(freq)` - Convert frequency to band index
- `getBandName(idx)` - Get friendly band name (e.g., "20m", "40m")

**Supported Bands:**
The firmware supports 11 bands (indices 0-10):
- Index 0: 160m, Index 1: 80m, Index 2: 60m, Index 3: 40m, Index 4: 30m, Index 5: 20m (default startup), Index 6: 17m, Index 7: 15m, Index 8: 12m, Index 9: 10m, Index 10: 6m

### 2. **CatWifiClient** (`src/CatWifiClient.h`)
Manages WiFi connectivity and CAT protocol communication with the IC-705 transceiver.

**Key Methods:**
- `setConfig()` - Set WiFi and server parameters
- `begin()` - Start WiFi connection with event-driven callbacks
- `update()` - Non-blocking state machine for socket management
- `isConnected()` - Check both WiFi and socket connection status
- `sendCommand(cmd)` - Send a CAT command and receive response

**Features:**
- Event-driven WiFi management
- Exponential backoff for connection retries (500ms → 30s max)
- Non-blocking socket operations
- Automatic reconnection on disconnection

### 3. **UI System** (`src/ui.h/cpp`)
Handles all display rendering and status visualization on the M5 Stack LCD.

**Key Functions:**
- `updateConnectionUI()` - Display WiFi, CAT, and KXPA status indicators
- `drawLeftSprite()` - Render band, power, temperature, SWR values
- `drawRightSprite()` - Render antenna, mode, faults, voltage values
- `showPowerOffWarning()` - Display warning before auto power-off

**Display Layout:**
- **Line 1 (Top)**: Connection status and menu hints
- **Lines 2-3 (Left Panel)**: Band name, power output, temperature, SWR
- **Lines 2-3 (Right Panel)**: Antenna selection, mode, fault codes, voltage
- **Line 4 (Bottom)**: Menu instructions and status

### 4. **Main Application** (`src/main.cpp`)
Orchestrates the dual-core architecture, configuration management, and overall control flow.

**Key Responsibilities:**
- Initializes hardware, WiFi, and serial connections
- Manages shared state and synchronization
- Implements button handling and band selection logic
- Handles configuration mode and parameter storage
- Implements safety power-off mechanism

---

## Software Behavior

### Manual Band Switching

When **NOT connected to CAT** (IC-705), you can manually select bands using the physical buttons:

| Button | Action | Effect |
|--------|--------|--------|
| **A** | Press or hold | Band UP (increases band index, up to max) |
| **C** | Press or hold | Band DOWN (decreases band index, down to min) |
| **B** | Press | Confirm selection and apply band change |

**Workflow:**
1. Press **A** or **C** to preview band selection (updates display)
2. Press **B** to confirm and send the band change to KXPA100
3. The band is applied immediately once the amplifier responds

**Button Repeat:**
- First repeat after 400ms
- Subsequent repeats every 150ms (for rapid band selection)

### CAT Operation (Automatic Band Switching)

When **connected to the IC-705 via CAT**, band switching is **automatic**:

1. The backend task periodically sends the CAT command `f\n` to the IC-705
2. The transceiver responds with the current operating frequency
3. The firmware calculates which band the frequency belongs to
4. If the band differs from the current amplifier band, it automatically switches the KXPA100 to match

**Important Notes:**
- Manual band switching buttons are **disabled** while CAT is connected to prevent conflicts
- CAT takes priority: if the frequency changes on IC-705, the amplifier automatically follows
- The system checks CAT every 200ms (backend poll rate)

### Connection Monitoring

The system monitors three connection states:

1. **WiFi Status**
   - Displays connection strength indicator
   - Automatically reconnects with exponential backoff

2. **CAT Status**
   - Monitored by periodic commands to IC-705
   - Timeout: 10 seconds
   - Automatic reconnection on loss

3. **KXPA100 Status**
   - Checked by serial commands to amplifier
   - Baud rate: 38400, inverted logic
   - **Critical**: If lost for 30 seconds, device powers off (safety feature)

### Power-Off Safety Feature

To prevent damage, the device automatically powers off if the KXPA100 becomes unreachable:

- **0-25 seconds**: Normal operation
- **25 seconds**: Warning message displayed on screen
- **30 seconds**: Device powers off automatically
- **Abort**: Press any button (A, B, or C) to abort power-off and reset the timer

This prevents uncontrolled amplifier operation if the remote loses connection.

---

## Initial Configuration with Terminal

### Entering Configuration Mode

Configuration mode can be entered in two ways:

1. **First Boot**: If no configuration is stored, the device automatically enters config mode
2. **Manual Entry**: Hold **Button A + Button C** at startup (before the main UI appears)

### Configuration Process

Once in configuration mode, you'll see a message on the M5 Stack screen:
```
CONFIG MODE
Entering configuration mode.
Use the terminal to enter values.
```

Open a **Serial Terminal** connected to the M5 Stack's USB port at **115200 baud** and enter the following values when prompted:

#### Step 1: WiFi SSID
```
> Enter WiFi SSID:
> MyWiFiNetwork
```
Enter the name of your WiFi network.

#### Step 2: WiFi Password
```
> Enter WiFi password (leave blank if none):
> MyWiFiPassword
```
Enter the WiFi password. You can leave this blank if your network has no password.

#### Step 3: CAT Server IP Address
```
> Enter CAT server IP address:
> 192.168.1.100
```
Enter the IP address of the computer running the CAT server (the machine connected to your IC-705).

#### Step 4: CAT Server Port
```
> Enter CAT server port:
> 19090
```
Enter the port number your CAT server is listening on (default: 19090 for many CAT software).

**Port Validation**: The port must be a number between 1 and 65535.

All input during configuration is done via the **Serial Terminal** only.

### Saving Configuration

Once all values are entered, the firmware displays:
```
CONFIG SAVED
Configuration completed.
Restarting normal operation...
```

The configuration is automatically saved to the M5 Stack's **non-volatile flash memory** and will persist across power-offs.

### Editing Configuration Later

To edit the configuration after initial setup:
1. Power cycle the M5 Stack
2. Immediately hold **Button A + Button C** until "CONFIG MODE" appears
3. Repeat the configuration steps above

---

## Hardware Setup

### Connections

**KXPA100 Serial Connection:**
- RX (to KXPA100 TX) → GPIO 16
- TX (to KXPA100 RX) → GPIO 17
- GND → GND
- Settings: 38400 baud, inverted logic, 8N1

**WiFi:**
- Built-in to ESP32 (uses internal antenna by default)

**USB Serial (Configuration & Debugging):**
- USB-C to your computer
- Default: 115200 baud

### Display

- M5 Stack's built-in 2-inch TFT LCD (320×240 resolution)
- Optimized for viewing distance of ~1 meter

---

## Troubleshooting

### KXPA100 Not Detected
- Check serial connections (RX/TX, GND)
- Verify baud rate on amplifier: should be 38400
- Check if KXPA100 is powered on
- Look at debug output on serial monitor (115200 baud)

### WiFi Won't Connect
- Verify SSID and password are correct
- Check if WiFi network is within range
- Try reconfiguring with correct credentials (hold A+C at startup)

### CAT Commands Not Working
- Verify CAT server IP and port are correct
- Ensure IC-705 is connected to the CAT server
- Check that CAT server software is running
- Verify network connectivity between M5 Stack and CAT server

### Auto Power-Off Triggered
- Check KXPA100 power and serial connection
- If connection is flaky, press any button to abort shutdown and investigate
- Power on KXPA100 if it was turned off

---

## Author

**René Mederlet (HB9HGW)**  
Date: 15.08.2025

---

## License

See the LICENSE file in this repository.
