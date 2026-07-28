/*
 * ================================================================
 *  SMART IoT ATTENDANCE SYSTEM — STAGE 6 (PRO ULTIMATE)
 *  ESP8266 NodeMCU + R307 Fingerprint + OLED SSD1306
 *
 *  FEATURE HIGHLIGHTS & UPGRADES:
 *    + Captive Portal Wi-Fi Manager (AP Hotspot: SmartAttendance-AP)
 *    + LittleFS File System Storage (Config, Users & Offline Logs)
 *    + 500+ Record Offline Buffer with CSV Download from Web UI
 *    + 2-Minute Anti-Passback Cooldown with OLED Alert & Beep
 *    + Wireless Web OTA Firmware Updater (/update)
 *    + Dynamic Timezone UTC Offset Settings
 *    + User Database Backup (JSON Export) & Restore (JSON Import)
 *    + Non-blocking OLED Graphics & Sound/LED Feedback Engine
 *
 *  PIN SUMMARY:
 *    D1  → SCL (OLED)
 *    D2  → SDA (OLED)
 *    D3  → Green LED (active HIGH)
 *    D4  → Red LED   (active HIGH)
 *    D5  → Fingerprint RX
 *    D6  → Fingerprint TX
 *    D7  → Buzzer (active HIGH)
 * ================================================================
 */

#include <Adafruit_Fingerprint.h>
#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPUpdateServer.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <EEPROM.h>
#include <time.h>

// ===== PINS =====
#define PIN_LED_GREEN D3
#define PIN_LED_RED   D4
#define PIN_BUZZER    D7

// ===== OLED =====
#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// ===== Fingerprint =====
SoftwareSerial mySerial(D5, D6);
Adafruit_Fingerprint finger = Adafruit_Fingerprint(&mySerial);

// ===== Web Server & Services =====
ESP8266WebServer server(80);
ESP8266HTTPUpdateServer httpUpdater;
DNSServer dnsServer;
const byte DNS_PORT = 53;

// ===== CONSTANTS =====
#define MAX_USERS         127
#define EEPROM_SIZE       6900
#define RECORD_SIZE       49
#define NAME_LEN          32
#define ROLE_LEN          16
#define COOLDOWN_MS       120000   // 2 minutes (120,000 ms) Anti-Passback

// ===== CONFIGURATION STRUCT =====
struct SystemConfig {
  char ssid[32];
  char password[64];
  char webPass[32];
  char scriptURL[256];
  char sheetsURL[256];
  long tzOffset;  // in seconds (e.g. 19800 for IST UTC+5:30)
} sysConfig;

struct UserRecord {
  char    name[NAME_LEN];
  char    role[ROLE_LEN];
  uint8_t valid;
};

// ===== RUNTIME STATE =====
bool          lastState[MAX_USERS + 1];
String        lastSeen[MAX_USERS + 1];
unsigned long lastScanMillis[MAX_USERS + 1];  // Anti-passback timer

bool          isAPMode       = false;
bool          enrollMode     = false;
int           enrollID       = -1;
int           enrollStep     = 0;
unsigned long enrollTimeout  = 0;

// LED timers
unsigned long ledGreenOff    = 0;
unsigned long ledRedOff      = 0;
bool          ledGreenBlink  = false;
unsigned long ledBlinkNext   = 0;
int           ledBlinkCount  = 0;

// Enrollment LED alternating
bool          enrollLedState = false;
unsigned long enrollLedNext  = 0;

// Daily reset
String        lastDate = "";

// Session Auth
String        sessionToken  = "";
bool          sessionActive = false;

// OLED Animation Engine State
unsigned long oledAnimNext  = 0;
int           oledAnimFrame = 0;
bool          oledIdle      = true;

// Background Send Queue
bool          pendingSend    = false;
int           pendingId      = 0;
String        pendingName    = "";
String        pendingDate    = "";
String        pendingTime    = "";
String        pendingTs      = "";
String        pendingType    = "";
bool          pendingOffline = false;
unsigned long pendingAfter   = 0;

// ================================================================
//  PROTOTYPES
// ================================================================
void      loadConfig();
void      saveConfig();
void      startAPMode();
void      handleRoot();
void      handleLogin();
void      handleLogout();
void      handleDashboard();
void      handleUsers();
void      handleStartEnroll();
void      handleEditUser();
void      handleDeleteUser();
void      handleRecords();
void      handleDownloadCSV();
void      handleSettings();
void      handleSaveSettings();
void      handleExportUsers();
void      handleImportUsers();
void      handleStatus();
bool      isAuthenticated();
String    generateToken();
void      eepromWriteUser(int id, const char* name, const char* role);
UserRecord eepromReadUser(int id);
void      eepromDeleteUser(int id);
void      bufferRecordToFile(uint8_t id, const char* name, uint8_t type, const char* ts);
void      flushBufferFile();
int       getOfflineRecordCount();
void      clearOfflineBufferFile();
String    getTimeStr();
String    getDateStr();
String    getTimestamp();
int       getFingerprintID();
void      sendToGoogle(int id, String name, String date, String t, String ts, String type);
void      showMessage(String l1, String l2 = "", String l3 = "");
void      updateOledAnimation();
void      drawScanAnimation();
void      drawAlreadyScanned(String name);
void      drawResultScreen(String name, String role, String type, String t, bool offline);
void      drawSyncScreen(int total, int done);
void      drawEnrollScreen(int step, int id, String name);
void      drawBootSplash();
void      drawWifiConnecting(int frame);
void      drawWifiOK(String ip);
void      drawAPModeBanner(String apIP);
void      drawOfflineBanner();
void      drawSensorOK();
void      drawBar(int x, int y, int w, int h, int pct);
void      drawCentered(String txt, int y, int size = 1);
void      drawUnknownFinger();
void      beepSuccess(bool isIn);
void      beepFail();
void      beepEnroll();
void      beepAlreadyScanned();
void      setLedSuccess(bool isIn);
void      setLedFail();
void      updateLeds();
String    htmlHeader(String title);
String    htmlFooter();
String    htmlNav(String active);

// ================================================================
//  CONFIG MANAGEMENT (LittleFS)
// ================================================================
void loadConfig() {
  // Defaults (can be configured dynamically via Web UI or Captive Portal)
  strncpy(sysConfig.ssid, "YOUR_WIFI_SSID", sizeof(sysConfig.ssid));
  strncpy(sysConfig.password, "YOUR_WIFI_PASSWORD", sizeof(sysConfig.password));
  strncpy(sysConfig.webPass, "admin123", sizeof(sysConfig.webPass));
  strncpy(sysConfig.scriptURL, "https://script.google.com/macros/s/YOUR_SCRIPT_ID/exec", sizeof(sysConfig.scriptURL));
  strncpy(sysConfig.sheetsURL, "https://docs.google.com/spreadsheets/d/YOUR_SHEET_ID/edit", sizeof(sysConfig.sheetsURL));
  sysConfig.tzOffset = 19800; // IST UTC+5:30

  if (!LittleFS.exists("/config.bin")) {
    saveConfig();
    return;
  }
  File f = LittleFS.open("/config.bin", "r");
  if (f) {
    f.read((uint8_t*)&sysConfig, sizeof(sysConfig));
    f.close();
  }
}

void saveConfig() {
  File f = LittleFS.open("/config.bin", "w");
  if (f) {
    f.write((uint8_t*)&sysConfig, sizeof(sysConfig));
    f.close();
  }
}

// ================================================================
//  OFFLINE LOG FILE MANAGEMENT (LittleFS CSV)
// ================================================================
void bufferRecordToFile(uint8_t id, const char* name, uint8_t type, const char* ts) {
  File f = LittleFS.open("/offline_logs.csv", "a");
  if (f) {
    f.printf("%d,%s,%s,%s\n", id, name, (type == 0) ? "IN" : "OUT", ts);
    f.close();
    Serial.println("Offline log appended to LittleFS CSV.");
  }
}

int getOfflineRecordCount() {
  if (!LittleFS.exists("/offline_logs.csv")) return 0;
  File f = LittleFS.open("/offline_logs.csv", "r");
  if (!f) return 0;
  int count = 0;
  while (f.available()) {
    if (f.read() == '\n') count++;
  }
  f.close();
  return count;
}

void clearOfflineBufferFile() {
  if (LittleFS.exists("/offline_logs.csv")) {
    LittleFS.remove("/offline_logs.csv");
  }
}

void flushBufferFile() {
  int total = getOfflineRecordCount();
  if (total == 0) return;

  File f = LittleFS.open("/offline_logs.csv", "r");
  if (!f) return;

  drawSyncScreen(total, 0);
  Serial.println("Flushing " + String(total) + " offline records from LittleFS");

  int sent = 0;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) continue;

    // Parse CSV line: ID,Name,Type,Timestamp
    int c1 = line.indexOf(',');
    int c2 = line.indexOf(',', c1 + 1);
    int c3 = line.indexOf(',', c2 + 1);

    if (c1 > 0 && c2 > 0 && c3 > 0) {
      int rid         = line.substring(0, c1).toInt();
      String name     = line.substring(c1 + 1, c2);
      String typeStr  = line.substring(c2 + 1, c3);
      String tsStr    = line.substring(c3 + 1);
      String dateStr  = tsStr.substring(0, 10);
      String timeStr  = tsStr.substring(11, 19);

      sendToGoogle(rid, name, dateStr, timeStr, tsStr, typeStr);
      sent++;
      drawSyncScreen(total, sent);
      delay(150);
    }
  }
  f.close();

  clearOfflineBufferFile();
  drawSyncScreen(sent, sent);
  delay(1800);
  oledIdle = true;
}

// ================================================================
//  SETUP
// ================================================================
void setup() {
  Serial.begin(115200);
  EEPROM.begin(EEPROM_SIZE);
  mySerial.begin(57600);
  Wire.begin(D2, D1);

  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_RED,   OUTPUT);
  pinMode(PIN_BUZZER,    OUTPUT);
  digitalWrite(PIN_LED_GREEN, LOW);
  digitalWrite(PIN_LED_RED,   LOW);
  digitalWrite(PIN_BUZZER,    LOW);

  // OLED
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED fail"); while (true);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(WHITE);

  // Initialize LittleFS
  if (!LittleFS.begin()) {
    Serial.println("LittleFS Mount Failed. Formatting...");
    LittleFS.format();
    LittleFS.begin();
  }

  // Load Saved Configuration
  loadConfig();

  // Boot Splash
  drawBootSplash();

  // Connect Wi-Fi
  WiFi.mode(WIFI_STA);
  WiFi.begin(sysConfig.ssid, sysConfig.password);
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries++ < 25) {
    drawWifiConnecting(tries);
    delay(400);
  }

  if (WiFi.status() != WL_CONNECTED) {
    // Launch Captive Portal AP Mode if Wi-Fi connection failed
    startAPMode();
  } else {
    drawWifiOK(WiFi.localIP().toString());
    Serial.println("IP: " + WiFi.localIP().toString());
    delay(1200);
  }

  // NTP Time Sync
  configTime(sysConfig.tzOffset, 0, "pool.ntp.org", "time.nist.gov");
  delay(1500);

  // Fingerprint Sensor
  finger.begin(57600);
  if (finger.verifyPassword()) {
    drawSensorOK();
    delay(800);
  } else {
    showMessage("SENSOR ERROR", "Check wiring!");
    while (true);
  }

  // Runtime State Init
  memset(lastState, false, sizeof(lastState));
  memset(lastScanMillis, 0, sizeof(lastScanMillis));
  for (int i = 0; i <= MAX_USERS; i++) lastSeen[i] = "--:--:--";

  // Flush buffered offline records if Wi-Fi is connected
  if (WiFi.status() == WL_CONNECTED && getOfflineRecordCount() > 0) {
    flushBufferFile();
  }

  // Web Server Route Handlers
  server.collectHeaders("Cookie");
  server.on("/",               handleRoot);
  server.on("/login",        HTTP_POST, handleLogin);
  server.on("/logout",         handleLogout);
  server.on("/dashboard",      handleDashboard);
  server.on("/users",          handleUsers);
  server.on("/enroll/start", HTTP_POST, handleStartEnroll);
  server.on("/user/edit",    HTTP_POST, handleEditUser);
  server.on("/user/delete",  HTTP_POST, handleDeleteUser);
  server.on("/records",        handleRecords);
  server.on("/records/download", handleDownloadCSV);
  server.on("/settings",       handleSettings);
  server.on("/settings/save", HTTP_POST, handleSaveSettings);
  server.on("/users/export",   handleExportUsers);
  server.on("/users/import", HTTP_POST, handleImportUsers);
  server.on("/status",         handleStatus);

  // Setup Web OTA Updater at /update
  httpUpdater.setup(&server, "/update");

  server.onNotFound([]() {
    if (isAPMode) {
      server.sendHeader("Location", "http://192.168.4.1/settings");
      server.send(302);
    } else {
      server.sendHeader("Location", "/");
      server.send(302);
    }
  });

  server.begin();
  lastDate = getDateStr();
  oledIdle = true;
  Serial.println("Stage 6 Pro Running.");
}

// ================================================================
//  CAPTIVE PORTAL AP MODE
// ================================================================
void startAPMode() {
  isAPMode = true;
  WiFi.mode(WIFI_AP);
  WiFi.softAP("SmartAttendance-AP");
  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
  drawAPModeBanner(WiFi.softAPIP().toString());
  Serial.println("AP Mode started. IP: " + WiFi.softAPIP().toString());
  delay(2000);
}

// ================================================================
//  MAIN LOOP
// ================================================================
void loop() {
  if (isAPMode) {
    dnsServer.processNextRequest();
  }
  server.handleClient();
  updateLeds();

  // Auto Wi-Fi Reconnect (if not in AP Mode)
  static unsigned long lastWifiCheck = 0;
  if (!isAPMode && millis() - lastWifiCheck > 6000) {
    lastWifiCheck = millis();
    if (WiFi.status() != WL_CONNECTED) {
      WiFi.reconnect();
    } else if (getOfflineRecordCount() > 0) {
      flushBufferFile();
    }
  }

  // Daily Midnight Reset
  String today = getDateStr();
  if (today != lastDate && today != "1970-01-01") {
    lastDate = today;
    memset(lastState, false, sizeof(lastState));
    memset(lastScanMillis, 0, sizeof(lastScanMillis));
    for (int i = 0; i <= MAX_USERS; i++) lastSeen[i] = "--:--:--";
    display.clearDisplay();
    display.setTextColor(WHITE);
    drawCentered("New Day!", 20);
    drawCentered(today, 34);
    drawCentered("States Reset", 48);
    display.display();
    delay(2000);
    oledIdle = true;
  }

  // Fingerprint Enrollment Workflow
  if (enrollMode) {
    unsigned long now = millis();
    if (now > enrollTimeout) {
      enrollMode = false; enrollID = -1; enrollStep = 0;
      digitalWrite(PIN_LED_GREEN, LOW);
      digitalWrite(PIN_LED_RED,   LOW);
      drawEnrollScreen(5, enrollID, "");
      beepFail();
      delay(2000);
      oledIdle = true;
      return;
    }
    if (now > enrollLedNext) {
      enrollLedState = !enrollLedState;
      digitalWrite(PIN_LED_GREEN, enrollLedState ? HIGH : LOW);
      digitalWrite(PIN_LED_RED,  enrollLedState ? LOW  : HIGH);
      enrollLedNext = now + 400;
    }
    if (enrollStep == 0) {
      drawEnrollScreen(0, enrollID, "");
      if (finger.getImage() == FINGERPRINT_OK &&
          finger.image2Tz(1) == FINGERPRINT_OK) {
        enrollStep = 1;
        drawEnrollScreen(1, enrollID, "");
        delay(1500);
        while (finger.getImage() != FINGERPRINT_NOFINGER) delay(50);
        drawEnrollScreen(2, enrollID, "");
        enrollTimeout = millis() + 15000;
      }
    } else {
      if (finger.getImage() == FINGERPRINT_OK &&
          finger.image2Tz(2) == FINGERPRINT_OK) {
        bool ok = (finger.createModel()    == FINGERPRINT_OK) &&
                  (finger.storeModel(enrollID) == FINGERPRINT_OK);
        digitalWrite(PIN_LED_GREEN, LOW);
        digitalWrite(PIN_LED_RED,   LOW);
        if (ok) {
          drawEnrollScreen(3, enrollID, "");
          beepEnroll();
          digitalWrite(PIN_LED_GREEN, HIGH);
          delay(2000);
          digitalWrite(PIN_LED_GREEN, LOW);
        } else {
          drawEnrollScreen(4, enrollID, "");
          beepFail();
          setLedFail();
        }
        enrollMode = false; enrollStep = 0;
        delay(500);
        oledIdle = true;
      }
    }
    return;
  }

  // Background Send Queue Processing
  if (pendingSend && millis() >= pendingAfter) {
    pendingSend = false;
    if (!pendingOffline) {
      sendToGoogle(pendingId, pendingName, pendingDate, pendingTime, pendingTs, pendingType);
      drawResultScreen(pendingName, "", pendingType, pendingTime, false);
    } else {
      bufferRecordToFile((uint8_t)pendingId, pendingName.c_str(), (pendingType == "IN") ? 0 : 1, pendingTs.c_str());
      drawResultScreen(pendingName, "", pendingType, pendingTime, true);
    }
    oledIdle     = false;
    oledAnimNext = millis() + 3000;
  }

  // Idle Animation Timeout Reset
  if (!oledIdle && !pendingSend && millis() >= oledAnimNext) {
    oledIdle = true;
  }

  if (oledIdle) updateOledAnimation();

  // Attendance Fingerprint Scan
  int id = getFingerprintID();
  if (id > 0 && id <= MAX_USERS) {
    UserRecord u = eepromReadUser(id);
    String name  = (u.valid == 1) ? String(u.name) : "User #" + String(id);
    String role  = (u.valid == 1) ? String(u.role) : "General";

    // ── 2-MINUTE ANTI-PASSBACK COOLDOWN GUARD ──
    unsigned long nowMillis = millis();
    if (lastScanMillis[id] > 0 && (nowMillis - lastScanMillis[id] < COOLDOWN_MS)) {
      drawAlreadyScanned(name);
      beepAlreadyScanned();
      setLedFail();
      oledIdle     = false;
      oledAnimNext = millis() + 2500;
      return;
    }
    lastScanMillis[id] = nowMillis;

    String t    = getTimeStr();
    String d    = getDateStr();
    String ts   = d + " " + t;
    String type = lastState[id] ? "OUT" : "IN";
    lastState[id] = !lastState[id];
    lastSeen[id]  = t;

    beepSuccess(type == "IN");
    setLedSuccess(type == "IN");

    drawScanAnimation();
    delay(500);

    pendingId      = id;
    pendingName    = name;
    pendingDate    = d;
    pendingTime    = t;
    pendingTs      = ts;
    pendingType    = type;
    pendingOffline = (WiFi.status() != WL_CONNECTED);
    pendingSend    = true;
    pendingAfter   = millis() + 600;
    oledIdle       = false;

  } else if (id == -2) {
    drawUnknownFinger();
    beepFail();
    setLedFail();
    oledIdle     = false;
    oledAnimNext = millis() + 2500;
  }
}

// ================================================================
//  AUDIO BUZZER FEEDBACK
// ================================================================
void beepSuccess(bool isIn) {
  if (isIn) {
    for (int i = 0; i < 2; i++) {
      digitalWrite(PIN_BUZZER, HIGH); delay(90);
      digitalWrite(PIN_BUZZER, LOW);  delay(90);
    }
  } else {
    digitalWrite(PIN_BUZZER, HIGH); delay(450);
    digitalWrite(PIN_BUZZER, LOW);
  }
}

void beepFail() {
  for (int i = 0; i < 3; i++) {
    digitalWrite(PIN_BUZZER, HIGH); delay(60);
    digitalWrite(PIN_BUZZER, LOW);  delay(60);
  }
}

void beepAlreadyScanned() {
  // Double low tone warning
  digitalWrite(PIN_BUZZER, HIGH); delay(150);
  digitalWrite(PIN_BUZZER, LOW);  delay(100);
  digitalWrite(PIN_BUZZER, HIGH); delay(150);
  digitalWrite(PIN_BUZZER, LOW);
}

void beepEnroll() {
  int lens[] = {80, 130, 220};
  for (int i = 0; i < 3; i++) {
    digitalWrite(PIN_BUZZER, HIGH); delay(lens[i]);
    digitalWrite(PIN_BUZZER, LOW);  delay(80);
  }
}

// ================================================================
//  LED CONTROLLER
// ================================================================
void setLedSuccess(bool isIn) {
  if (isIn) {
    digitalWrite(PIN_LED_GREEN, HIGH);
    digitalWrite(PIN_LED_RED,   LOW);
    ledGreenOff   = millis() + 3000;
    ledGreenBlink = false;
  } else {
    ledGreenBlink = true;
    ledBlinkCount = 4;
    ledBlinkNext  = millis();
    ledGreenOff   = millis() + 1200;
    digitalWrite(PIN_LED_RED, LOW);
  }
}

void setLedFail() {
  digitalWrite(PIN_LED_GREEN, LOW);
  digitalWrite(PIN_LED_RED,   HIGH);
  ledRedOff = millis() + 2000;
}

void updateLeds() {
  unsigned long now = millis();
  if (ledGreenBlink && ledBlinkCount > 0 && now >= ledBlinkNext) {
    bool on = (ledBlinkCount % 2 == 0);
    digitalWrite(PIN_LED_GREEN, on ? HIGH : LOW);
    ledBlinkCount--;
    ledBlinkNext = now + 250;
    if (ledBlinkCount == 0) {
      digitalWrite(PIN_LED_GREEN, LOW);
      ledGreenBlink = false;
    }
  }
  if (!ledGreenBlink && ledGreenOff > 0 && now >= ledGreenOff) {
    digitalWrite(PIN_LED_GREEN, LOW);
    ledGreenOff = 0;
  }
  if (ledRedOff > 0 && now >= ledRedOff) {
    digitalWrite(PIN_LED_RED, LOW);
    ledRedOff = 0;
  }
}

// ================================================================
//  AUTH MANAGEMENT
// ================================================================
bool isAuthenticated() {
  if (isAPMode) return true; // AP mode doesn't require session token
  if (!sessionActive || sessionToken == "") return false;
  String cookie = server.header("Cookie");
  return cookie.indexOf("sid=" + sessionToken) >= 0;
}

String generateToken() {
  randomSeed(micros());
  String t = "";
  for (int i = 0; i < 20; i++) t += String((char)('a' + random(26)));
  return t;
}

// ================================================================
//  WEB ROUTE HANDLERS
// ================================================================
void handleRoot() {
  if (isAuthenticated()) { server.sendHeader("Location","/dashboard"); server.send(302); return; }
  bool err = server.hasArg("err");
  String html = F("<!DOCTYPE html><html><head>"
    "<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Login | Attendance</title>"
    "<link href='https://fonts.googleapis.com/css2?family=Space+Mono:wght@400;700&family=Syne:wght@800&display=swap' rel='stylesheet'>"
    "<style>"
    "*{margin:0;padding:0;box-sizing:border-box}"
    "body{min-height:100vh;background:#070d0a;display:flex;align-items:center;justify-content:center;font-family:'Space Mono',monospace}"
    ".card{background:rgba(255,255,255,.04);border:1px solid rgba(0,210,140,.25);border-radius:18px;padding:48px 40px;width:320px;backdrop-filter:blur(16px)}"
    "h1{font-family:'Syne',sans-serif;font-size:22px;color:#e8fff4;text-align:center;letter-spacing:2px}"
    ".sub{color:#3a6a55;font-size:10px;text-align:center;margin-top:4px;letter-spacing:3px;margin-bottom:28px}"
    "label{display:block;font-size:10px;letter-spacing:2px;color:#3a6a55;margin-bottom:7px}"
    "input{width:100%;background:rgba(0,210,140,.05);border:1px solid rgba(0,210,140,.2);border-radius:9px;padding:13px 14px;color:#b8ffe0;font-family:'Space Mono',monospace;font-size:13px;outline:none}"
    "button{margin-top:20px;width:100%;background:linear-gradient(135deg,#00d28c,#009e6a);border:none;border-radius:9px;padding:14px;color:#001a0e;font-family:'Space Mono',monospace;font-size:13px;font-weight:700;cursor:pointer}"
    ".err{margin-top:14px;color:#ff6b6b;font-size:11px;text-align:center;background:rgba(255,107,107,.08);border:1px solid rgba(255,107,107,.2);border-radius:7px;padding:9px}"
    "</style></head><body><div class='card'>"
    "<h1>ATTENDANCE</h1><div class='sub'>IOT PRO SYSTEM</div>"
    "<form method='POST' action='/login'>"
    "<label>PASSWORD</label>"
    "<input type='password' name='pass' placeholder='Enter password' autofocus>"
    "<button type='submit'>ENTER SYSTEM &rarr;</button>"
    "</form>");
  if (err) html += "<div class='err'>Wrong password — try again</div>";
  html += "</div></body></html>";
  server.send(200, "text/html", html);
}

void handleLogin() {
  if (server.arg("pass") == String(sysConfig.webPass)) {
    sessionToken  = generateToken();
    sessionActive = true;
    server.sendHeader("Set-Cookie", "sid=" + sessionToken + "; Path=/; HttpOnly");
    server.sendHeader("Location", "/dashboard");
    server.send(302);
  } else {
    server.sendHeader("Location", "/?err=1");
    server.send(302);
  }
}

void handleLogout() {
  sessionActive = false; sessionToken = "";
  server.sendHeader("Set-Cookie", "sid=; Path=/; Expires=Thu, 01 Jan 1970 00:00:01 GMT");
  server.sendHeader("Location", "/"); server.send(302);
}

void handleDashboard() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  int total = 0, inCount = 0;
  for (int i = 1; i <= MAX_USERS; i++) {
    if (eepromReadUser(i).valid == 1) total++;
    if (lastState[i]) inCount++;
  }
  bool wifiOk = (WiFi.status() == WL_CONNECTED);
  int offlineLogs = getOfflineRecordCount();

  String html = htmlHeader("Dashboard") + htmlNav("dashboard");
  html += "<div class='page-header'><h2>DASHBOARD</h2><span class='badge'>LIVE</span></div>";

  html += "<div class='stats-grid'>";
  html += "<div class='stat-card'><div class='stat-icon'>👥</div><div class='stat-val'>" + String(total) + "</div><div class='stat-label'>ENROLLED</div></div>";
  html += "<div class='stat-card accent'><div class='stat-icon'>✅</div><div class='stat-val'>" + String(inCount) + "</div><div class='stat-label'>PRESENT</div></div>";
  html += "<div class='stat-card'><div class='stat-icon'>📶</div><div class='stat-val'>" + String(WiFi.RSSI()) + "</div><div class='stat-label'>RSSI dBm</div></div>";
  html += "</div>";

  if (offlineLogs > 0) {
    html += "<div class='alert-warn'>● " + String(offlineLogs) + " offline log(s) stored in LittleFS — <a href='/records/download' style='color:#f5a623;font-weight:bold'>Download CSV</a></div>";
  } else {
    html += "<div class='alert-ok-sm'>● Cloud sync OK — all records uploaded</div>";
  }

  html += "<div class='section-title'>QUICK ACTIONS</div>";
  html += "<div class='actions-grid'>"
          "<a href='/users' class='action-btn'>👤 Manage Users</a>"
          "<a href='/records' class='action-btn accent'>📊 Records &amp; CSV</a>"
          "<a href='/settings' class='action-btn'>⚙️ System Settings</a>"
          "<a href='/update' class='action-btn'>🚀 Web OTA Update</a>"
          "</div>";

  html += "<div class='section-title'>SYSTEM INFO</div><div class='status-box'>";
  html += "<div class='status-row'><span>IP Address</span><span class='mono'>" + (isAPMode ? WiFi.softAPIP().toString() + " (AP)" : WiFi.localIP().toString()) + "</span></div>";
  html += "<div class='status-row'><span>Current Time</span><span class='mono' id='st'>--:--:--</span></div>";
  html += "<div class='status-row'><span>Date</span><span class='mono'>" + getDateStr() + "</span></div>";
  html += "<div class='status-row'><span>Wi-Fi Status</span><span class='" + String(wifiOk?"ok":"err") + "'>" + String(wifiOk?"● CONNECTED": (isAPMode?"● CAPTIVE PORTAL AP":"● OFFLINE")) + "</span></div>";
  html += "<div class='status-row'><span>Anti-Passback Guard</span><span class='ok'>● ACTIVE (2 min)</span></div>";
  html += "</div>";

  html += "<div class='section-title'>TODAY'S ATTENDANCE</div>";
  html += "<div class='table-wrap'><table id='attTable'><thead><tr><th>ID</th><th>NAME</th><th>ROLE</th><th>STATUS</th><th>LAST SEEN</th></tr></thead><tbody id='attBody'>";
  html += "<tr><td colspan='5' style='text-align:center;color:#3a6a55;padding:16px'>Loading...</td></tr></tbody></table></div>";

  html += R"rawHTML(
<script>
function refreshStatus(){
  fetch('/status').then(r=>r.json()).then(d=>{
    var el=document.getElementById('st');
    if(el) el.textContent=d.time;
    var body=document.getElementById('attBody');
    if(!body) return;
    if(!d.users||d.users.length===0){
      body.innerHTML='<tr><td colspan="5" style="text-align:center;color:#3a6a55;padding:16px">No scans recorded today</td></tr>';
      return;
    }
    var html='';
    d.users.forEach(function(u){
      var st=u.status==='IN'?'<span class="in-badge">IN</span>':'<span class="out-badge">OUT</span>';
      html+='<tr><td>#'+u.id+'</td><td>'+u.name+'</td><td><span class="role-badge">'+u.role+'</span></td><td>'+st+'</td><td class="mono">'+u.last+'</td></tr>';
    });
    body.innerHTML=html;
  }).catch(function(){});
}
refreshStatus();
setInterval(refreshStatus,10000);
</script>
)rawHTML";

  html += htmlFooter();
  server.send(200, "text/html", html);
}

void handleUsers() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  String html = htmlHeader("Users") + htmlNav("users");
  html += "<div class='page-header'><h2>MANAGE USERS</h2></div>";
  if (server.hasArg("ok"))  html += "<div class='alert-ok'>✓ " + server.arg("ok") + "</div>";
  if (server.hasArg("err")) html += "<div class='alert-err'>✗ " + server.arg("err") + "</div>";

  html += "<div class='card enroll-card'><div class='card-title'>➕ ENROLL NEW FINGERPRINT</div>";
  html += "<form method='POST' action='/enroll/start'><div class='form-row'>";
  html += "<div class='field'><label>ID (1-127)</label><input type='number' name='id' min='1' max='127' required placeholder='e.g. 1'></div>";
  html += "<div class='field'><label>NAME</label><input type='text' name='name' required placeholder='Full Name' maxlength='31'></div>";
  html += "<div class='field'><label>ROLE</label><select name='role'><option>Student</option><option>Staff</option><option>Mentor</option><option>Manager</option></select></div>";
  html += "</div><button type='submit' class='btn-enroll'>⚡ START ENROLLMENT</button></form></div>";

  html += "<div class='section-title'>ENROLLED USERS</div><div class='table-wrap'>";
  html += "<table><thead><tr><th>ID</th><th>NAME</th><th>ROLE</th><th>STATUS</th><th>ACTIONS</th></tr></thead><tbody>";
  bool any = false;
  for (int i = 1; i <= MAX_USERS; i++) {
    UserRecord u = eepromReadUser(i);
    if (u.valid != 1) continue;
    any = true;
    String st = lastState[i] ? "<span class='in-badge'>IN</span>" : "<span class='out-badge'>OUT</span>";
    html += "<tr><td>#" + String(i) + "</td><td>" + String(u.name) + "</td>";
    html += "<td><span class='role-badge'>" + String(u.role) + "</span></td><td>" + st + "</td>";
    html += "<td><div class='act-row'>";
    html += "<button class='btn-edit' onclick=\"openEdit(" + String(i) + ",'" + String(u.name) + "','" + String(u.role) + "')\">✏️ Edit</button>";
    html += "<form method='POST' action='/user/delete' style='display:inline' onsubmit=\"return confirm('Delete user #" + String(i) + "?')\">"
            "<input type='hidden' name='id' value='" + String(i) + "'>"
            "<button type='submit' class='btn-del'>🗑️</button></form>";
    html += "</div></td></tr>";
  }
  if (!any) html += "<tr><td colspan='5' style='text-align:center;color:#3a6a55;padding:24px'>No users enrolled yet</td></tr>";
  html += "</tbody></table></div>";

  html += "<div id='editModal' class='modal' style='display:none'><div class='modal-box'>";
  html += "<div class='card-title'>✏️ EDIT USER</div>";
  html += "<form method='POST' action='/user/edit'>";
  html += "<input type='hidden' name='id' id='eid'>";
  html += "<div class='field' style='margin-bottom:12px'><label>NAME</label><input type='text' name='name' id='ename' maxlength='31'></div>";
  html += "<div class='field' style='margin-bottom:16px'><label>ROLE</label><select name='role' id='erole'><option>Student</option><option>Staff</option><option>Mentor</option><option>Manager</option></select></div>";
  html += "<div class='btn-row'><button type='submit' class='btn-save'>💾 Save</button>";
  html += "<button type='button' onclick=\"document.getElementById('editModal').style.display='none'\" class='btn-cancel'>Cancel</button></div>";
  html += "</form></div></div>";
  html += "<script>function openEdit(id,name,role){document.getElementById('eid').value=id;document.getElementById('ename').value=name;document.getElementById('erole').value=role;document.getElementById('editModal').style.display='flex';}</script>";

  html += htmlFooter();
  server.send(200, "text/html", html);
}

void handleStartEnroll() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  int id = server.arg("id").toInt();
  String nm = server.arg("name"), rl = server.arg("role");
  if (id < 1 || id > MAX_USERS || nm.length() == 0) {
    server.sendHeader("Location", "/users?err=Invalid+ID+or+name"); server.send(302); return;
  }
  eepromWriteUser(id, nm.c_str(), rl.c_str());
  enrollID = id; enrollStep = 0; enrollMode = true;
  enrollTimeout = millis() + 20000; enrollLedNext = millis(); enrollLedState = false;
  drawEnrollScreen(0, id, nm);
  server.sendHeader("Location", "/users?ok=Enrolling+" + nm + "+watch+OLED");
  server.send(302);
}

void handleEditUser() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  int id = server.arg("id").toInt();
  String nm = server.arg("name"), rl = server.arg("role");
  if (id > 0 && id <= MAX_USERS && nm.length() > 0) {
    eepromWriteUser(id, nm.c_str(), rl.c_str());
    server.sendHeader("Location", "/users?ok=User+updated");
  } else server.sendHeader("Location", "/users?err=Update+failed");
  server.send(302);
}

void handleDeleteUser() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  int id = server.arg("id").toInt();
  if (id > 0 && id <= MAX_USERS) {
    eepromDeleteUser(id);
    finger.deleteModel(id);
    lastState[id] = false;
    lastSeen[id]  = "--:--:--";
    server.sendHeader("Location", "/users?ok=User+deleted");
  } else server.sendHeader("Location", "/users?err=Delete+failed");
  server.send(302);
}

void handleRecords() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  int logsCount = getOfflineRecordCount();

  String html = htmlHeader("Records") + htmlNav("records");
  html += "<div class='page-header'><h2>ATTENDANCE RECORDS</h2></div>";
  html += "<div class='card' style='text-align:center;padding:36px 20px'>";
  html += "<div style='font-size:42px;margin-bottom:12px'>📊</div>";
  html += "<div style='color:#c8ffee;font-size:14px;margin-bottom:8px'>Cloud &amp; Offline Storage Sync</div>";
  html += "<div style='color:#3a6a55;font-size:11px;margin-bottom:16px'>Records automatically upload to Google Sheets when online.</div>";

  if (logsCount > 0) {
    html += "<div style='color:#f5a623;font-size:12px;margin-bottom:20px'>⚠️ " + String(logsCount) + " offline record(s) pending cloud upload</div>";
    html += "<a href='/records/download' class='action-btn accent' style='display:inline-block;padding:12px 28px;margin-bottom:12px'>📥 Download Offline CSV Log</a><br>";
  } else {
    html += "<div style='color:#00d28c;font-size:12px;margin-bottom:20px'>✅ All records uploaded to cloud</div>";
  }

  html += "<a href='" + String(sysConfig.sheetsURL) + "' target='_blank' class='action-btn' style='display:inline-block;padding:12px 28px'>🔗 Open Google Sheets Spreadsheet &rarr;</a>";
  html += "</div>" + htmlFooter();
  server.send(200, "text/html", html);
}

void handleDownloadCSV() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  if (!LittleFS.exists("/offline_logs.csv")) {
    server.send(200, "text/csv", "ID,Name,Type,Timestamp\n");
    return;
  }
  File f = LittleFS.open("/offline_logs.csv", "r");
  server.sendHeader("Content-Type", "text/csv");
  server.sendHeader("Content-Disposition", "attachment; filename=\"attendance_offline_logs.csv\"");
  server.streamFile(f, "text/csv");
  f.close();
}

void handleSettings() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  String html = htmlHeader("Settings") + htmlNav("settings");
  html += "<div class='page-header'><h2>SYSTEM SETTINGS</h2></div>";
  if (server.hasArg("ok")) html += "<div class='alert-ok'>✓ " + server.arg("ok") + "</div>";

  html += "<div class='card'><div class='card-title'>⚙️ CONFIGURATION</div>";
  html += "<form method='POST' action='/settings/save'>";
  html += "<div class='field' style='margin-bottom:12px'><label>WI-FI SSID</label><input type='text' name='ssid' value='" + String(sysConfig.ssid) + "' required></div>";
  html += "<div class='field' style='margin-bottom:12px'><label>WI-FI PASSWORD</label><input type='password' name='pass' value='" + String(sysConfig.password) + "' required></div>";
  html += "<div class='field' style='margin-bottom:12px'><label>ADMIN DASHBOARD PASSWORD</label><input type='text' name='webPass' value='" + String(sysConfig.webPass) + "' required></div>";
  html += "<div class='field' style='margin-bottom:12px'><label>GOOGLE SCRIPT URL</label><input type='text' name='scriptURL' value='" + String(sysConfig.scriptURL) + "' required></div>";
  html += "<div class='field' style='margin-bottom:12px'><label>TIMEZONE OFFSET (SECONDS)</label><input type='number' name='tz' value='" + String(sysConfig.tzOffset) + "' placeholder='e.g. 19800 for IST (+5:30)'></div>";
  html += "<button type='submit' class='btn-enroll'>💾 SAVE CONFIGURATION</button>";
  html += "</form></div>";

  html += "<div class='card'><div class='card-title'>💾 USER DATABASE BACKUP &amp; RESTORE</div>";
  html += "<a href='/users/export' class='action-btn accent' style='display:inline-block;padding:12px 20px;margin-bottom:16px'>📥 Export Users (JSON)</a>";
  html += "<form method='POST' action='/users/import' style='margin-top:12px'>";
  html += "<div class='field' style='margin-bottom:12px'><label>PASTE BACKUP JSON DATA</label><textarea name='jsonData' style='width:100%;height:80px;background:rgba(0,210,140,.05);border:1px solid rgba(0,210,140,.2);border-radius:8px;color:#c8ffee;font-family:monospace;padding:8px'></textarea></div>";
  html += "<button type='submit' class='btn-enroll'>⚡ RESTORE USERS DATABASE</button>";
  html += "</form></div>";

  html += htmlFooter();
  server.send(200, "text/html", html);
}

void handleSaveSettings() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  if (server.hasArg("ssid")) strncpy(sysConfig.ssid, server.arg("ssid").c_str(), sizeof(sysConfig.ssid));
  if (server.hasArg("pass")) strncpy(sysConfig.password, server.arg("pass").c_str(), sizeof(sysConfig.password));
  if (server.hasArg("webPass")) strncpy(sysConfig.webPass, server.arg("webPass").c_str(), sizeof(sysConfig.webPass));
  if (server.hasArg("scriptURL")) strncpy(sysConfig.scriptURL, server.arg("scriptURL").c_str(), sizeof(sysConfig.scriptURL));
  if (server.hasArg("tz")) sysConfig.tzOffset = server.arg("tz").toInt();

  saveConfig();
  server.sendHeader("Location", "/settings?ok=Settings+Saved+Successfully");
  server.send(302);
}

void handleExportUsers() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  String json = "[";
  bool first = true;
  for (int i = 1; i <= MAX_USERS; i++) {
    UserRecord u = eepromReadUser(i);
    if (u.valid != 1) continue;
    if (!first) json += ",";
    first = false;
    json += "{\"id\":" + String(i) + ",\"name\":\"" + String(u.name) + "\",\"role\":\"" + String(u.role) + "\"}";
  }
  json += "]";
  server.sendHeader("Content-Type", "application/json");
  server.sendHeader("Content-Disposition", "attachment; filename=\"users_backup.json\"");
  server.send(200, "application/json", json);
}

void handleImportUsers() {
  if (!isAuthenticated()) { server.sendHeader("Location","/"); server.send(302); return; }
  String data = server.arg("jsonData");
  if (data.length() > 0) {
    int idx = 0;
    while ((idx = data.indexOf("{\"id\":", idx)) >= 0) {
      int idEnd = data.indexOf(",", idx);
      int nameStart = data.indexOf("\"name\":\"", idx) + 8;
      int nameEnd = data.indexOf("\"", nameStart);
      int roleStart = data.indexOf("\"role\":\"", idx) + 8;
      int roleEnd = data.indexOf("\"", roleStart);

      if (idEnd > 0 && nameEnd > 0 && roleEnd > 0) {
        int id = data.substring(idx + 6, idEnd).toInt();
        String nm = data.substring(nameStart, nameEnd);
        String rl = data.substring(roleStart, roleEnd);
        if (id > 0 && id <= MAX_USERS) {
          eepromWriteUser(id, nm.c_str(), rl.c_str());
        }
      }
      idx += 5;
    }
    server.sendHeader("Location", "/settings?ok=Users+Restored+Successfully");
  } else {
    server.sendHeader("Location", "/settings?err=Import+Failed");
  }
  server.send(302);
}

void handleStatus() {
  bool wifiOk = (WiFi.status() == WL_CONNECTED);
  String json = "{";
  json += "\"time\":\"" + getTimeStr() + "\",";
  json += "\"date\":\"" + getDateStr() + "\",";
  json += "\"wifi\":" + String(wifiOk ? "true" : "false") + ",";
  json += "\"buffer\":" + String(getOfflineRecordCount()) + ",";
  json += "\"users\":[";

  bool first = true;
  for (int i = 1; i <= MAX_USERS; i++) {
    UserRecord u = eepromReadUser(i);
    if (u.valid != 1) continue;
    if (lastSeen[i] == "--:--:--") continue;
    if (!first) json += ",";
    first = false;
    json += "{\"id\":" + String(i) + ",\"name\":\"" + String(u.name) + "\",\"role\":\"" + String(u.role) + "\",\"status\":\"" + String(lastState[i] ? "IN" : "OUT") + "\",\"last\":\"" + lastSeen[i] + "\"}";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

// ================================================================
//  HTML LAYOUT HELPERS
// ================================================================
String htmlHeader(String title) {
  String h = "<!DOCTYPE html><html><head>"
    "<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>" + title + " | Attendance Pro</title>"
    "<link href='https://fonts.googleapis.com/css2?family=Space+Mono:wght@400;700&family=Syne:wght@800&display=swap' rel='stylesheet'>"
    "<style>"
    "*{margin:0;padding:0;box-sizing:border-box}"
    "body{min-height:100vh;background:#070d0a;color:#c8ffee;font-family:'Space Mono',monospace;font-size:13px;padding-bottom:70px}"
    ".wrap{max-width:900px;margin:0 auto;padding:16px}"
    "nav.topnav{display:flex;align-items:center;gap:4px;background:rgba(255,255,255,.03);border:1px solid rgba(0,210,140,.15);border-radius:12px;padding:10px 16px;margin-bottom:20px;flex-wrap:wrap}"
    "nav.topnav .brand{font-family:'Syne',sans-serif;font-size:14px;font-weight:800;color:#00d28c;margin-right:auto}"
    "nav.topnav a{color:#3a6a55;text-decoration:none;padding:6px 12px;border-radius:6px;font-size:11px;transition:all .2s}"
    "nav.topnav a:hover,nav.topnav a.active{background:rgba(0,210,140,.1);color:#00d28c}"
    "nav.topnav a.logout{color:#ff6b6b}"
    ".page-header{display:flex;align-items:center;gap:12px;margin-bottom:20px}"
    ".page-header h2{font-family:'Syne',sans-serif;font-size:20px;color:#e8fff4}"
    ".badge{background:#00d28c;color:#001a0e;font-size:9px;font-weight:700;padding:3px 8px;border-radius:20px}"
    ".stats-grid{display:grid;grid-template-columns:repeat(3,1fr);gap:12px;margin-bottom:16px}"
    ".stat-card{background:rgba(255,255,255,.03);border:1px solid rgba(0,210,140,.15);border-radius:12px;padding:20px;text-align:center}"
    ".stat-card.accent{background:rgba(0,210,140,.06);border-color:rgba(0,210,140,.3)}"
    ".stat-val{font-family:'Syne',sans-serif;font-size:26px;font-weight:800;color:#00d28c}"
    ".stat-label{font-size:9px;color:#3a6a55;margin-top:4px}"
    ".section-title{font-size:10px;letter-spacing:3px;color:#3a6a55;margin:16px 0 8px}"
    ".actions-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:12px;margin-bottom:16px}"
    ".action-btn{background:rgba(255,255,255,.04);border:1px solid rgba(0,210,140,.2);border-radius:10px;padding:14px;color:#c8ffee;text-decoration:none;text-align:center;font-size:12px;transition:all .2s;display:block}"
    ".action-btn:hover{background:rgba(0,210,140,.1);border-color:#00d28c;color:#00d28c}"
    ".action-btn.accent{background:rgba(0,210,140,.07);border-color:rgba(0,210,140,.3)}"
    ".status-box{background:rgba(255,255,255,.03);border:1px solid rgba(0,210,140,.15);border-radius:12px;margin-bottom:16px}"
    ".status-row{display:flex;justify-content:space-between;padding:11px 16px;border-bottom:1px solid rgba(0,210,140,.06)}"
    ".status-row:last-child{border-bottom:none}"
    ".mono{font-family:monospace;color:#00d28c}"
    ".ok{color:#00d28c}.err{color:#ff6b6b}"
    ".card{background:rgba(255,255,255,.03);border:1px solid rgba(0,210,140,.15);border-radius:12px;padding:20px;margin-bottom:14px}"
    ".card-title{font-family:'Syne',sans-serif;font-size:13px;color:#e8fff4;margin-bottom:14px}"
    ".form-row{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:12px;margin-bottom:14px}"
    ".field{display:flex;flex-direction:column;gap:5px}"
    "label{font-size:10px;color:#3a6a55}"
    "input,select{background:rgba(0,210,140,.05);border:1px solid rgba(0,210,140,.2);border-radius:8px;padding:11px;color:#c8ffee;font-family:monospace;font-size:12px;outline:none}"
    ".btn-enroll{background:linear-gradient(135deg,#00d28c,#009e6a);border:none;border-radius:8px;padding:13px;color:#001a0e;font-family:monospace;font-size:12px;font-weight:700;cursor:pointer;width:100%}"
    ".table-wrap{overflow-x:auto;border-radius:12px;border:1px solid rgba(0,210,140,.15);margin-bottom:16px}"
    "table{width:100%;border-collapse:collapse}"
    "thead{background:rgba(0,210,140,.07)}"
    "th{padding:11px 14px;text-align:left;font-size:10px;color:#3a6a55}"
    "td{padding:11px 14px;border-bottom:1px solid rgba(0,210,140,.06);vertical-align:middle}"
    ".role-badge{background:rgba(0,210,140,.1);border:1px solid rgba(0,210,140,.25);border-radius:4px;padding:2px 8px;font-size:10px}"
    ".in-badge{background:rgba(0,210,140,.15);color:#00d28c;border-radius:4px;padding:2px 8px;font-size:10px;font-weight:700}"
    ".out-badge{background:rgba(255,107,107,.1);color:#ff6b6b;border-radius:4px;padding:2px 8px;font-size:10px;font-weight:700}"
    ".act-row{display:flex;gap:6px}"
    ".btn-edit{background:rgba(100,150,255,.1);border:1px solid rgba(100,150,255,.3);border-radius:6px;padding:6px 10px;color:#9ab0ff;font-size:10px;cursor:pointer}"
    ".btn-del{background:rgba(255,107,107,.1);border:1px solid rgba(255,107,107,.3);border-radius:6px;padding:6px 10px;color:#ff6b6b;font-size:11px;cursor:pointer}"
    ".modal{display:flex;position:fixed;inset:0;background:rgba(0,0,0,.8);align-items:center;justify-content:center;z-index:1000;padding:16px}"
    ".modal-box{background:#0a1410;border:1px solid rgba(0,210,140,.3);border-radius:16px;padding:28px;width:100%;max-width:320px}"
    ".btn-row{display:flex;gap:10px;margin-top:16px}"
    ".btn-save{flex:1;background:linear-gradient(135deg,#00d28c,#009e6a);border:none;border-radius:8px;padding:12px;color:#001a0e;font-size:12px;font-weight:700;cursor:pointer}"
    ".btn-cancel{flex:1;background:rgba(255,255,255,.05);border:1px solid rgba(255,255,255,.1);border-radius:8px;padding:12px;color:#3a6a55;font-size:12px;cursor:pointer}"
    ".alert-ok{background:rgba(0,210,140,.1);border:1px solid rgba(0,210,140,.3);border-radius:8px;padding:11px 14px;color:#00d28c;margin-bottom:14px;font-size:12px}"
    ".alert-ok-sm{background:rgba(0,210,140,.07);border:1px solid rgba(0,210,140,.2);border-radius:8px;padding:10px 14px;color:#00d28c;margin-bottom:14px;font-size:11px}"
    ".alert-err{background:rgba(255,107,107,.1);border:1px solid rgba(255,107,107,.3);border-radius:8px;padding:11px 14px;color:#ff6b6b;margin-bottom:14px;font-size:12px}"
    ".alert-warn{background:rgba(245,166,35,.08);border:1px solid rgba(245,166,35,.3);border-radius:8px;padding:10px 14px;color:#f5a623;margin-bottom:14px;font-size:11px}"
    "</style></head><body><div class='wrap'>\n";
  return h;
}

String htmlNav(String active) {
  String n = "<nav class='topnav'><span class='brand'>⚡ ATTENDANCE PRO</span>";
  n += "<a href='/dashboard'" + String(active=="dashboard"?" class='active'":"") + ">Dashboard</a>";
  n += "<a href='/users'"     + String(active=="users"    ?" class='active'":"") + ">Users</a>";
  n += "<a href='/records'"   + String(active=="records"  ?" class='active'":"") + ">Records</a>";
  n += "<a href='/settings'"  + String(active=="settings" ?" class='active'":"") + ">Settings</a>";
  n += "<a href='/update'>OTA</a>";
  n += "<a href='/logout' class='logout'>Logout</a></nav>\n";
  return n;
}

String htmlFooter() {
  return "<div style='text-align:center;padding:28px 0 12px;color:#1a3a2a;font-size:10px'>"
         "ESP8266 SMART ATTENDANCE ULTIMATE SYSTEM &copy; 2026</div></div></body></html>";
}

// ================================================================
//  EEPROM USER STORAGE
// ================================================================
int eepromOffset(int id) { return (id - 1) * RECORD_SIZE; }

void eepromWriteUser(int id, const char* name, const char* role) {
  UserRecord u; memset(&u, 0, sizeof(u));
  strncpy(u.name, name, NAME_LEN - 1);
  strncpy(u.role, role, ROLE_LEN - 1);
  u.valid = 1;
  EEPROM.put(eepromOffset(id), u);
  EEPROM.commit();
}

UserRecord eepromReadUser(int id) {
  UserRecord u; EEPROM.get(eepromOffset(id), u); return u;
}

void eepromDeleteUser(int id) {
  UserRecord u; memset(&u, 0, sizeof(u));
  EEPROM.put(eepromOffset(id), u); EEPROM.commit();
}

// ================================================================
//  FINGERPRINT SENSOR
// ================================================================
int getFingerprintID() {
  uint8_t p = finger.getImage();
  if (p == FINGERPRINT_NOFINGER) return -1;
  if (p != FINGERPRINT_OK)       return -1;
  if (finger.image2Tz()         != FINGERPRINT_OK) return -1;
  p = finger.fingerFastSearch();
  if (p == FINGERPRINT_NOTFOUND) return -2;
  if (p != FINGERPRINT_OK)       return -1;
  return finger.fingerID;
}

// ================================================================
//  TIME UTILITIES
// ================================================================
String getTimeStr() {
  time_t now = time(nullptr);
  struct tm* t = localtime(&now);
  char buf[10]; strftime(buf, sizeof(buf), "%H:%M:%S", t);
  return String(buf);
}

String getDateStr() {
  time_t now = time(nullptr);
  struct tm* t = localtime(&now);
  char buf[12]; strftime(buf, sizeof(buf), "%Y-%m-%d", t);
  return String(buf);
}

String getTimestamp() { return getDateStr() + " " + getTimeStr(); }

// ================================================================
//  GOOGLE SHEETS HTTPS CLIENT
// ================================================================
void sendToGoogle(int id, String name, String date, String t, String ts, String type) {
  if (WiFi.status() != WL_CONNECTED) return;

  String safeName = name; safeName.replace(" ", "%20");
  String safeType = type;

  String urlCopy = sysConfig.scriptURL;
  int execIdx = urlCopy.indexOf("/exec");
  String scriptID = "";
  if (execIdx > 0) {
    int sIdx = urlCopy.lastIndexOf("/", execIdx - 1);
    scriptID = urlCopy.substring(sIdx + 1, execIdx);
  }

  String getPath = "/macros/s/" + scriptID + "/exec"
                   "?timestamp=" + ts + "&name=" + safeName +
                   "&roll=" + String(id) + "&date=" + date +
                   "&time=" + t + "&type=" + safeType;
  getPath.replace(" ", "%20");
  getPath.replace(":", "%3A");

  Serial.println("Sending GET to Google: " + getPath);

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(4096, 512);

  if (!client.connect("script.google.com", 443)) {
    Serial.println("SSL connect FAILED");
    return;
  }

  client.println("GET " + getPath + " HTTP/1.1");
  client.println("Host: script.google.com");
  client.println("User-Agent: ESP8266");
  client.println("Connection: close");
  client.println();

  unsigned long deadline = millis() + 8000;
  while (client.connected() && millis() < deadline) {
    while (client.available()) client.read();
    delay(10);
  }
  client.stop();
}

// ================================================================
//  OLED GRAPHICS & ANIMATION ENGINE
// ================================================================
void drawBar(int x, int y, int w, int h, int pct) {
  display.drawRect(x, y, w, h, WHITE);
  int fill = (int)((float)pct / 100.0 * (w - 2));
  if (fill > 0) display.fillRect(x + 1, y + 1, fill, h - 2, WHITE);
}

void drawCentered(String txt, int y, int size) {
  display.setTextSize(size);
  int w = txt.length() * 6 * size;
  display.setCursor((128 - w) / 2, y);
  display.println(txt);
}

void drawBootSplash() {
  for (int p = 0; p <= 100; p += 5) {
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(2);
    display.setCursor(10, 4);
    display.println("ATTEND");
    display.setTextSize(1);
    display.setCursor(10, 24);
    display.println("Smart IoT Pro System");
    drawBar(4, 42, 120, 8, p);
    display.setCursor(55, 54);
    display.print(String(p) + "%");
    display.display();
    delay(25);
  }
  delay(250);
}

void drawWifiConnecting(int frame) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  drawCentered("Connecting WiFi", 8);
  String dots = "";
  for (int i = 0; i < (frame % 4); i++) dots += ".";
  drawCentered(dots, 22);

  int cx = 64, cy = 50;
  for (int r = 0; r < 3; r++) {
    if ((frame / 2) % 3 >= r) display.drawCircle(cx, cy + 8, 6 + r * 4, WHITE);
  }
  display.fillCircle(cx, cy + 8, 2, WHITE);
  display.display();
}

void drawWifiOK(String ip) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.fillRoundRect(54, 2, 20, 20, 4, WHITE);
  display.setTextColor(BLACK);
  display.setTextSize(2);
  display.setCursor(57, 4);
  display.print("v");
  display.setTextColor(WHITE);
  display.setTextSize(1);
  drawCentered("WiFi Connected", 28);
  drawCentered(ip, 42);
  display.display();
}

void drawAPModeBanner(String apIP) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.fillRoundRect(2, 2, 124, 20, 4, WHITE);
  display.setTextColor(BLACK);
  display.setTextSize(1);
  display.setCursor(8, 8);
  display.println("SETUP AP HOTSPOT");
  display.setTextColor(WHITE);
  drawCentered("SmartAttendance-AP", 28);
  drawCentered("Browse to " + apIP, 42);
  drawCentered("To set WiFi & Config", 54);
  display.display();
}

void drawSensorOK() {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  drawCentered("Fingerprint", 8);
  drawCentered("Sensor Ready", 20);
  int cx = 64, cy = 46;
  display.drawCircle(cx, cy, 3, WHITE);
  display.drawCircle(cx, cy, 6, WHITE);
  display.drawCircle(cx, cy, 9, WHITE);
  display.drawCircle(cx, cy, 12, WHITE);
  display.display();
}

void updateOledAnimation() {
  if (millis() < oledAnimNext) return;
  oledAnimNext = millis() + 500;
  oledAnimFrame++;

  bool wifi = (WiFi.status() == WL_CONNECTED);

  display.clearDisplay();
  display.setTextColor(WHITE);

  int cx = 64, cy = 36;
  int pulse = (oledAnimFrame % 4);
  for (int r = 3; r <= 3 + pulse * 2; r += 2) display.drawCircle(cx, cy, r, WHITE);
  display.fillCircle(cx, cy, 2, WHITE);

  display.setTextSize(1);
  drawCentered("Place Finger", 56);

  String t = getTimeStr();
  display.setTextSize(1);
  display.setCursor(2, 0);
  display.print(t);

  if (wifi) {
    display.drawCircle(118, 4, 2, WHITE);
    display.drawCircle(118, 4, 5, WHITE);
    display.fillCircle(118, 4, 1, WHITE);
  } else if (isAPMode) {
    display.fillRoundRect(88, 0, 38, 10, 2, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(90, 1);
    display.print("AP MODE");
    display.setTextColor(WHITE);
  } else {
    display.fillRoundRect(93, 0, 33, 10, 2, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(95, 1);
    display.print("OFFLINE");
    display.setTextColor(WHITE);
  }

  int logs = getOfflineRecordCount();
  if (logs > 0) {
    display.setTextSize(1);
    display.setCursor(2, 54);
    display.print("[" + String(logs) + " log]");
  }

  display.display();
}

void drawScanAnimation() {
  for (int r = 4; r <= 20; r += 8) {
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.fillCircle(64, 32, r - 2, WHITE);
    display.drawCircle(64, 32, r + 2, WHITE);
    display.display();
    delay(50);
  }
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  drawCentered("Identified!", 24);
  drawCentered("Processing...", 38);
  display.display();
}

void drawAlreadyScanned(String name) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.fillRoundRect(2, 2, 124, 18, 3, WHITE);
  display.setTextColor(BLACK);
  display.setTextSize(1);
  display.setCursor(8, 7);
  display.print("! ALREADY SCANNED !");
  display.setTextColor(WHITE);
  drawCentered(name, 26);
  drawCentered("Anti-Passback Cooldown", 40);
  drawCentered("Wait 2 mins", 54);
  display.display();
}

void drawResultScreen(String name, String role, String type, String t, bool offline) {
  display.clearDisplay();
  display.setTextColor(WHITE);

  if (type == "IN") {
    display.fillRoundRect(2, 0, 40, 14, 3, WHITE);
    display.setTextColor(BLACK);
    display.setTextSize(1);
    display.setCursor(9, 3);
    display.print("IN");
    display.setTextColor(WHITE);
  } else {
    display.drawRoundRect(2, 0, 44, 14, 3, WHITE);
    display.setTextSize(1);
    display.setCursor(9, 3);
    display.print("OUT");
  }

  display.setTextSize(1);
  display.setCursor(70, 3);
  display.print(t);

  display.setTextSize(1);
  drawCentered(name, 20);
  display.drawLine(10, 32, 118, 32, WHITE);

  display.setTextSize(2);
  drawCentered(type == "IN" ? "CHECK IN" : "CHECK OUT", 38);

  display.setTextSize(1);
  if (offline) {
    display.fillRoundRect(2, 55, 124, 9, 2, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(8, 56);
    display.print("SAVED OFFLINE CSV LOG");
    display.setTextColor(WHITE);
  } else {
    display.setCursor(30, 56);
    display.print("Sent to cloud");
  }
  display.display();
}

void drawUnknownFinger() {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.fillRoundRect(52, 4, 24, 24, 4, WHITE);
  display.setTextColor(BLACK);
  display.setTextSize(2);
  display.setCursor(57, 8);
  display.print("X");
  display.setTextColor(WHITE);
  display.setTextSize(1);
  drawCentered("Unknown Finger", 34);
  drawCentered("Not Registered", 46);
  drawCentered("Try Again", 56);
  display.display();
}

void drawSyncScreen(int total, int done) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  if (done < total) {
    drawCentered("Syncing LittleFS Logs", 4);
    drawCentered(String(done) + " / " + String(total), 24);
    int pct = (total > 0) ? (done * 100 / total) : 0;
    drawBar(4, 44, 120, 10, pct);
  } else {
    display.fillRoundRect(52, 4, 24, 24, 4, WHITE);
    display.setTextColor(BLACK);
    display.setTextSize(2);
    display.setCursor(57, 8);
    display.print("v");
    display.setTextColor(WHITE);
    display.setTextSize(1);
    drawCentered("Sync Complete!", 34);
    drawCentered(String(total) + " records sent", 46);
  }
  display.display();
}

void drawEnrollScreen(int step, int id, String name) {
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  drawCentered("ENROLL  #" + String(id), 0);
  display.drawLine(0, 12, 128, 12, WHITE);

  int cx = 64;
  display.drawCircle(cx, 34, 3,  WHITE);
  display.drawCircle(cx, 34, 7,  WHITE);
  display.drawCircle(cx, 34, 11, WHITE);

  String msg1, msg2;
  switch (step) {
    case 0: msg1 = "Place"; msg2 = "Finger..."; break;
    case 1: msg1 = "Remove"; msg2 = "Finger"; break;
    case 2: msg1 = "Place SAME"; msg2 = "Finger Again"; break;
    case 3: msg1 = "Enrolled!"; msg2 = "Success"; break;
    case 4: msg1 = "FAILED"; msg2 = "Try Again"; break;
    case 5: msg1 = "Timeout"; msg2 = "Try Again"; break;
    default: msg1 = ""; msg2 = "";
  }
  drawCentered(msg1, 50);
  drawCentered(msg2, 57);
  display.display();
}

void showMessage(String l1, String l2, String l3) {
  display.clearDisplay();
  display.setTextSize(1); display.setTextColor(WHITE);
  display.setCursor(0, 0);  display.println(l1);
  if (l2 != "") { display.setCursor(0, 22); display.println(l2); }
  if (l3 != "") { display.setCursor(0, 44); display.println(l3); }
  display.display();
}
