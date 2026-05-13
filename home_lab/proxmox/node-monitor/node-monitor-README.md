# T-Display S3 — Homelab Node Monitor

## Overview

A live Proxmox cluster monitor running on a LilyGo T-Display S3. Displays CPU, RAM, network, and VM/container stats per node. Cycles through nodes via physical buttons. Pulls data from the Proxmox REST API over HTTPS.

---

## Hardware

| Component | Details |
|-----------|---------|
| Board | LilyGo T-Display S3 |
| Display | ST7789 320x170 (8-bit parallel) |
| Connectivity | WiFi (ESP32-S3) |
| Buttons | IO0 (prev node), IO14 (next node) |

---

## Features

- Live CPU usage with bar graph + 30-sample history graph
- RAM usage with GB used/total
- Network in/out (KB/s or MB/s auto-scale)
- Running VM and container count
- Auto-refresh every 10 seconds
- Countdown timer to next refresh
- Online/offline status per node
- WiFi signal strength display

---

## Software Dependencies

Install all via Arduino IDE Library Manager:

| Library | Author | Purpose |
|---------|--------|---------|
| TFT_eSPI | Bodmer | Display driver |
| ArduinoJson | Benoit Blanchon (v6.x) | Parse Proxmox API responses |
| WiFi | Built-in ESP32 | WiFi connectivity |
| HTTPClient | Built-in ESP32 | HTTP/HTTPS requests |
| WiFiClientSecure | Built-in ESP32 | HTTPS with self-signed cert |

---

## Arduino IDE Setup

### 1. Board Support

- In Preferences → Additional Boards Manager URLs add:
  `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
- Boards Manager → install **esp32 by Espressif Systems** (3.3.8+)
- Select board: **ESP32S3 Dev Module**

### 2. TFT_eSPI Configuration

The T-Display S3 uses 8-bit parallel — NOT SPI. Must use the correct setup file.

Clone the official LilyGo repo to get the correct pin config:

```bash
cd ~/Documents/Arduino/libraries
git clone https://github.com/Xinyuan-LilyGO/T-Display-S3.git
```

Copy the official setup file:

```bash
cp ~/Documents/Arduino/libraries/T-Display-S3/lib/TFT_eSPI/User_Setups/Setup206_LilyGo_T_Display_S3.h \
   ~/Documents/Arduino/libraries/TFT_eSPI/User_Setups/Setup206_LilyGo_T_Display_S3.h
```

In `~/Documents/Arduino/libraries/TFT_eSPI/User_Setup_Select.h`:
- Comment out any active `#include` line
- Add: `#include <User_Setups/Setup206_LilyGo_T_Display_S3.h>`

### 3. Flashing

The S3 sometimes requires manual boot mode:
- Hold the **BOOT** button on the board
- Click Upload in Arduino IDE
- Release BOOT once "Connecting......" appears

---

## Proxmox API Token Setup

Create a token in Proxmox web UI:

`Datacenter → Permissions → API Tokens → Add`

| Field | Value |
|-------|-------|
| User | root@pam |
| Token ID | esp32monitor |
| Privilege Separation | Unticked |

Copy the token secret — it's only shown once.

Token format used in code:
```
PVEAPIToken=root@pam!esp32monitor=<your-token-secret>
```

---

## Code Configuration

Edit these values at the top of `homelab_node_monitor_s3.ino`:

```cpp
// WiFi — avoid special characters in SSID
const char* WIFI_SSID     = "HomeLab";
const char* WIFI_PASSWORD = "your_password";

// Proxmox — always point to pve1, it serves cluster-wide data
const char* PVE_HOST  = "192.168.10.55";
const int   PVE_PORT  = 8006;
const char* PVE_TOKEN = "PVEAPIToken=root@pam!esp32monitor=your-token-secret";

// Node names and IPs
const char* NODE_NAMES[] = { "pve1", "pve2", "pve3" };
const char* NODE_IPS[]   = { "192.168.10.55", "192.168.10.56", "192.168.10.57" };

// Refresh interval in milliseconds
#define REFRESH_MS 10000
```

---

## Network Architecture

```
T-Display S3
    │
    │ WiFi (HomeLab — 192.168.10.x)
    │
    ▼
DJA0231 Lab Router (192.168.10.1)
    │
    │ LAN
    ▼
Unmanaged Switch
    ├── pve1 (192.168.10.55) ← API queries go here
    ├── pve2 (192.168.10.56)
    └── pve3 (192.168.10.57)
```

All API calls go to pve1 — Proxmox serves cluster-wide data from any node so this is fine.

---

## Known Issues and Fixes

**WiFi fails to connect**
- Special characters in SSID (especially `@`) cause ESP32 connection failures
- Rename the WiFi network to avoid `@`, `!`, `#` and similar characters
- This was the root cause — `H0mL@b` was renamed to `HomeLab`

**Display blank after flash**
- T-Display S3 uses 8-bit parallel interface, NOT SPI
- Using the wrong TFT_eSPI setup file (e.g. Setup25 for T-Display v1.1) will produce a blank screen
- Must use Setup206 from the official LilyGo T-Display S3 repo

**Upload fails — no serial data received**
- Hold BOOT button while clicking upload
- Release after "Connecting......" appears in output

**All nodes show offline**
- Proxmox uses HTTPS with a self-signed certificate
- Must use `WiFiClientSecure` with `client.setInsecure()` instead of plain HTTP

---

## File Structure

```
home_lab/
└── proxmox/
    ├── migration/
    │   └── proxmox-cluster-lab-migration.md
    └── node-monitor/
        ├── homelab_node_monitor_s3.ino
        └── README.md  ← this file
```
