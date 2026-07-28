# Smart IoT Attendance System ⚡

A feature-packed, production-ready, open-source IoT attendance system built with **ESP8266 NodeMCU**, **R307 Optical Fingerprint Sensor**, **SSD1306 OLED Display**, **LittleFS File Storage**, and an **embedded Web Dashboard** with real-time cloud sync to **Google Sheets**.

Developed & Maintained by **[Captain-Labs](https://github.com/Captain-Labs)** under the [MIT License](./LICENSE).

---

## 🎥 Video Demonstration

Watch the step-by-step video demonstration of the project showing **Fingerprint Enrollment**, **Live Attendance Check-IN / Check-OUT**, and **Google Sheets Cloud Syncing** in action:

<div align="center">
  <a href="https://youtube.com/shorts/dHauq2eiWko" target="_blank">
    <img src="https://img.youtube.com/vi/dHauq2eiWko/hqdefault.jpg" alt="Watch Full Demo Video on YouTube" width="100%" style="max-width:450px; border-radius:14px; border:2px solid #00d28c;">
  </a>
  <p><em>▶️ <strong>Click the image above to watch the full demonstration video on YouTube!</strong></em></p>
</div>

---

## 🌟 Key Features

* **⚡ Non-Blocking Execution (<500ms)**: Instant fingerprint identification and visual/audio feedback. Cloud HTTPS posts execute asynchronously in a background queue without freezing the device.
* **📶 Captive Portal Wi-Fi Manager**: Automatically launches an Access Point hotspot (`SmartAttendance-AP` at `192.168.4.1`) on connection failure to configure Wi-Fi, passwords, and URLs dynamically without re-flashing code.
* **📁 LittleFS 500+ Offline Buffer & CSV Export**: Buffer 500+ attendance logs in onboard flash storage during internet outages. Downloads directly as a `.csv` spreadsheet file from the Web UI and auto-flushes to Google Sheets when Wi-Fi returns.
* **🛡️ 2-Minute Anti-Passback Guard**: Prevents accidental duplicate scans from the same person within 120 seconds, displaying an OLED alert (`! ALREADY SCANNED !`) and double warning beep.
* **🎨 Dynamic OLED Graphics Engine**: Non-blocking 128x64 display featuring an animated boot splash with progress bar, live clock, pulsing fingerprint ring, Wi-Fi signal arcs, and result cards.
* **🚀 Wireless Web OTA Updates**: Upload compiled binary (`.bin`) firmware updates wirelessly over Wi-Fi via the `/update` endpoint.
* **👥 Web Dashboard & User Management**: Password-protected Web UI for enrolling fingerprints, editing/deleting users, live 10-second polling attendance table, timezone offset configuration, and **JSON User Database Backup & Restore**.
* **📊 100% Free Google Sheets Backend**: Automatically logs structured attendance rows (ID, Name, Date, Time, Check-IN/OUT) directly to Google Sheets via Google Apps Script with zero database subscription costs.

---

## 📸 Overview & Architecture

```
+-------------------+      +-------------------+      +-----------------------+
|  R307 Optical     |      |  ESP8266 NodeMCU  |      |   SSD1306 OLED (I2C)  |
|  Fingerprint      |----->|  Microcontroller  |----->|   Live Clock & Status |
|  Sensor (UART)    |      |  (Core Logic)     |      |   Animation Engine    |
+-------------------+      +---------+---------+      +-----------------------+
                                     |
             +-----------------------+-----------------------+
             |                       |                       |
             v                       v                       v
    +-----------------+     +-----------------+     +------------------+
    |  Buzzer & LEDs  |     |  LittleFS Flash |     |  Google Sheets   |
    |  Audio/Visual   |     |  500+ Offline   |     |  Cloud Sync      |
    |  Feedback       |     |  CSV Buffer     |     |  (HTTPS GET)     |
    +-----------------+     +-----------------+     +------------------+
```

---

## 🛠️ Hardware Requirements & Pin Summary

### Component List
| Component | Quantity | Description |
| :--- | :---: | :--- |
| **ESP8266 NodeMCU v3** | 1 | Microcontroller with Wi-Fi |
| **R307 Fingerprint Sensor** | 1 | Optical Fingerprint Module (UART 57600 baud) |
| **0.96" OLED SSD1306** | 1 | I2C Display (128x64 pixels, 0x3C address) |
| **Active Buzzer** | 1 | 5V Audio Feedback Buzzer |
| **5mm LEDs** | 2 | 1x Green (Status IN), 1x Red (Status OUT / Fail) |
| **Resistors** | 2 | 220Ω (for LEDs) |
| **Power Supply** | 1 | 5V / 1A Micro-USB adapter |

### Wiring Matrix
| NodeMCU Pin | GPIO | Connected Component | Function / Notes |
| :--- | :--- | :--- | :--- |
| **VIN / 5V** | — | VCC Pins | R307 (5V), Buzzer (5V) |
| **3V3** | — | OLED VCC | OLED 3.3V Power |
| **GND** | — | Common Ground | Connected to GND of all components |
| **D1** | GPIO 5 | OLED SCL | I2C Clock Line |
| **D2** | GPIO 4 | OLED SDA | I2C Data Line |
| **D3** | GPIO 0 | Green LED (+) | Active HIGH (via 220Ω resistor) |
| **D4** | GPIO 2 | Red LED (+) | Active HIGH (via 220Ω resistor) |
| **D5** | GPIO 14 | Fingerprint TX | SoftwareSerial RX (Receives from R307) |
| **D6** | GPIO 12 | Fingerprint RX | SoftwareSerial TX (Sends to R307) |
| **D7** | GPIO 13 | Buzzer (+) | Active HIGH Sound Output |

---

## 🌐 How to Access & Navigate the Web Dashboard

### Step 1: Discovering Your Device IP Address
Depending on your network environment, there are two ways to obtain the web address of your device:

#### Method A: Normal Wi-Fi Connection (Station Mode)
When connected to your local Wi-Fi router:
1. **OLED Screen**: The IP address (e.g. `192.168.1.105`) is displayed on the OLED screen immediately after boot connection.
2. **Serial Monitor**: Open Arduino IDE Serial Monitor at `115200` baud rate to view the IP printout.
3. **Router / Scanner**: Use network scanner apps like **Fing** (iOS/Android) or **Angry IP Scanner** (Desktop) to locate `ESP-XXXXXX` or `NodeMCU`.

#### Method B: Initial Setup / AP Hotspot Mode (Captive Portal)
If Wi-Fi is unconfigured or unable to connect:
1. The device automatically broadcasts a Wi-Fi Hotspot named **`SmartAttendance-AP`**.
2. Connect your smartphone or laptop Wi-Fi to **`SmartAttendance-AP`** (no password required).
3. Open any web browser and navigate to **`http://192.168.4.1`** (or accept the captive portal pop-up notification).

---

### Step 2: Logging In
1. Open your Web Browser (Chrome, Safari, Firefox, Edge, Mobile Browser).
2. Type `http://<YOUR_DEVICE_IP>` (e.g., `http://192.168.1.105`) in the address bar.
3. Enter the default Admin Password: **`admin123`**.
4. Click **ENTER SYSTEM →**. The system will issue a secure session cookie (`sid`) for authentication.

*(Note: You can change the admin password anytime in the **Settings** tab).*

---

### Step 3: Detailed Web Dashboard Guide

#### 1. 📊 Main Dashboard (`/dashboard`)
* **Live Stat Counters**:
  * **Enrolled Users**: Total registered fingerprints in EEPROM.
  * **Present Users**: Count of users currently checked `IN`.
  * **RSSI dBm**: Real-time Wi-Fi signal strength.
* **System Status Cards**: Shows IP Address, Current Time (NTP synced), Date, Wi-Fi Connection State, and Anti-Passback status.
* **Today's Attendance Live Table**: Displays an auto-refreshing table of today's check-in/check-out logs. The table updates automatically every **10 seconds** via AJAX polling without re-loading the page.

#### 2. 👥 Manage Users (`/users`)
* **Fingerprint Enrollment**:
  1. Input a User ID between `1` and `127`.
  2. Input Full Name (up to 31 characters) and select a Role (*Student, Staff, Mentor, Manager*).
  3. Click **⚡ START ENROLLMENT**.
  4. Follow the step-by-step instructions on the **OLED Screen** (place finger $\rightarrow$ remove finger $\rightarrow$ place same finger again).
* **Edit User Information**: Click the **✏️ Edit** button on any row to open an interactive modal dialog to update a user's name or role.
* **Delete User**: Click the **🗑️ Delete** button to erase the user details from EEPROM memory and clear the fingerprint template from the R307 sensor memory.

#### 3. 📊 Attendance Records (`/records`)
* **Cloud Sync Indicator**: Displays whether all records are synced or if records are pending upload.
* **📥 Download Offline CSV Log**: Click to download the stored `/offline_logs.csv` file directly to your PC/Phone. Format: `ID,Name,Status,Timestamp`.
* **🔗 Google Sheets Shortcut**: Direct link to open your live Google Spreadsheet in a new tab.

#### 4. ⚙️ Settings & Database Backup (`/settings`)
* **Configuration Form**:
  * **Wi-Fi SSID & Password**: Update network connection settings.
  * **Admin Password**: Change the Web UI login password.
  * **Google Script URL**: Update your Apps Script Web App endpoint.
  * **Timezone Offset (Seconds)**: Set custom UTC offsets (e.g., `19800` for India IST +5:30, `3600` for CET +1:00, `-18000` for EST -5:00).
* **💾 User Database Backup & Restore**:
  * **Export Users (JSON)**: Downloads a `users_backup.json` file containing all enrolled IDs, Names, and Roles.
  * **Restore Users**: Paste raw JSON data into the text field to bulk restore user records into memory.

#### 5. 🚀 Web OTA Firmware Update (`/update`)
* **Wireless Reflashing Guide**:
  1. In Arduino IDE, click **Sketch** $\rightarrow$ **Export Compiled Binary**.
  2. In the Web UI, navigate to `http://<IP>/update`.
  3. Click **Choose File** and select your `.bin` file.
  4. Click **Update Firmware**. The ESP8266 will upload the new firmware over Wi-Fi and reboot automatically.

---

## ☁️ Google Sheets Backend Setup Guide

1. Open [Google Sheets](https://sheets.new) and create a new spreadsheet named **Attendance System**.
2. Click **Extensions** $\rightarrow$ **Apps Script**.
3. Clear existing code in `Code.gs` and paste the contents of [`GoogleAppsScript.gs`](./GoogleAppsScript.gs).
4. Click **Save** (disk icon).
5. Click **Deploy** $\rightarrow$ **New deployment**.
6. Select **Type**: `Web app`.
7. Configure deployment settings:
   * **Description**: `Attendance Backend`
   * **Execute as**: `Me`
   * **Who has access**: **`Anyone`** *(CRITICAL: Must be set to 'Anyone' so ESP8266 can POST data)*.
8. Click **Deploy**, grant requested permissions, and copy the **Web App URL**.
9. Paste the URL into your device's **Settings** tab in the Web Dashboard.

---

## 💻 Software Setup & Installation

1. Install **Arduino IDE** (v1.8.x or v2.x).
2. Add ESP8266 board support:
   * Go to **File** $\rightarrow$ **Preferences**.
   * Add `https://arduino.esp8266.com/stable/package_esp8266com_index.json` to Additional Boards Manager URLs.
   * Go to **Tools** $\rightarrow$ **Board** $\rightarrow$ **Boards Manager**, search for `esp8266`, and install.
3. Install required libraries via **Tools** $\rightarrow$ **Manage Libraries**:
   * `Adafruit Fingerprint Sensor Library`
   * `Adafruit GFX Library`
   * `Adafruit SSD1306`
   * `LittleFS` *(included in ESP8266 core)*
   * `ESP8266HTTPUpdateServer` *(included in ESP8266 core)*
4. Open `SmartAttendanceSystem/SmartAttendanceSystem.ino` in Arduino IDE.
5. Board settings:
   * **Board**: `NodeMCU 1.0 (ESP-12E Module)`
   * **Flash Size**: `4MB (FS:2MB OTA:~1019KB)`
6. Connect NodeMCU via USB and click **Upload**.

---

## ❓ Troubleshooting & FAQs

| Issue | Root Cause | Solution |
| :--- | :--- | :--- |
| **OLED Screen Blank** | Incorrect I2C SDA/SCL wiring or address | Check D1 (SCL), D2 (SDA) wiring. Ensure OLED address is `0x3C`. |
| **Sensor Error on OLED** | Fingerprint RX/TX swapped | Swap SoftwareSerial pins: D5 goes to Sensor TX, D6 goes to Sensor RX. Ensure sensor gets 5V power. |
| **Captive Portal Not Opening** | Device connected to Wi-Fi already | Disconnect Wi-Fi router or force AP mode by erasing config via `/settings`. |
| **Google Sheets Not Syncing** | Apps Script permissions incorrect | Ensure Deployment access is set to **Anyone**. Re-deploy and update Script URL. |
| **Forgotten Web Password** | Config stored in LittleFS | Flash board with `Erase Flash: All Flash Contents` in Arduino IDE to reset default `admin123` password. |

---

## 📜 License

This project is open-source software licensed under the **[MIT License](./LICENSE)**.  
Created and maintained by **[Captain-Labs](https://github.com/Captain-Labs)**.
