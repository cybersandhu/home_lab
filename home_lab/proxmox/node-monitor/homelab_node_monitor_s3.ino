// =====================================================
// Homelab Node Monitor — LilyGo T-Display S3
// Pulls live stats from Proxmox API
// Display: ST7789 320x170 | Board: T-Display S3
// Cycle nodes with left/right buttons
// =====================================================

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TFT_eSPI.h>
#include <SPI.h>

// --- WiFi ---
const char* WIFI_SSID     = "H0mL@b";
const char* WIFI_PASSWORD = "Tr0pic@l-Kali-89#Lab";

// --- Proxmox API ---
const char* PVE_HOST      = "192.168.10.55";  // always query pve1, it serves cluster data
const int   PVE_PORT      = 8006;
const char* PVE_TOKEN     = "PVEAPIToken=root@pam!esp32monitor=1ec9c6ec-2174-4fbe-8571-cecdd5287f6a";

// --- Nodes ---
const int NODE_COUNT = 3;
const char* NODE_NAMES[] = { "pve1", "pve2", "pve3" };
const char* NODE_IPS[]   = { "192.168.10.55", "192.168.10.56", "192.168.10.57" };

// --- Buttons (T-Display S3) ---
#define BTN_LEFT  0   // IO0
#define BTN_RIGHT 14  // IO14

// --- Refresh interval ---
#define REFRESH_MS 10000  // 10 seconds

// --- Display ---
TFT_eSPI tft = TFT_eSPI();
TFT_eSprite sprite = TFT_eSprite(&tft);

// --- Colors ---
#define COL_BG       0x0000
#define COL_HEADER   0x0841
#define COL_TEXT     0xFFFF
#define COL_MUTED    0x8410
#define COL_ACCENT   0x055F
#define COL_GREEN    0x07E0
#define COL_ORANGE   0xFD20
#define COL_RED      0xF800
#define COL_BARTRACK 0x2104
#define COL_ONLINE   0x07E0
#define COL_OFFLINE  0xF800

// --- State ---
int   currentNode = 0;
float cpuUsage    = 0;
float ramUsage    = 0;
float ramTotal    = 0;
float ramUsed     = 0;
float netIn       = 0;
float netOut      = 0;
int   vmCount     = 0;
int   ctCount     = 0;
bool  nodeOnline  = false;
unsigned long lastRefresh = 0;
bool firstRun = true;

// CPU history for graph (last 30 samples)
#define GRAPH_POINTS 30
float cpuHistory[GRAPH_POINTS];
int   historyIndex = 0;
bool  historyFull  = false;

// =====================================================
void setup() {
  Serial.begin(115200);

  pinMode(BTN_LEFT,  INPUT_PULLUP);
  pinMode(BTN_RIGHT, INPUT_PULLUP);

  // Init display
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(COL_BG);

  // Init sprite (full screen buffer — no flicker)
  sprite.createSprite(320, 170);

  // Zero history
  memset(cpuHistory, 0, sizeof(cpuHistory));

  drawBoot();
  connectWiFi();

  fetchNodeStats();
  drawDashboard();
}

// =====================================================
void loop() {
  // Button handling
  if (digitalRead(BTN_LEFT) == LOW) {
    currentNode = (currentNode - 1 + NODE_COUNT) % NODE_COUNT;
    memset(cpuHistory, 0, sizeof(cpuHistory));
    historyIndex = 0;
    historyFull  = false;
    fetchNodeStats();
    drawDashboard();
    delay(300);
  }

  if (digitalRead(BTN_RIGHT) == LOW) {
    currentNode = (currentNode + 1) % NODE_COUNT;
    memset(cpuHistory, 0, sizeof(cpuHistory));
    historyIndex = 0;
    historyFull  = false;
    fetchNodeStats();
    drawDashboard();
    delay(300);
  }

  // Auto refresh
  if (firstRun || (millis() - lastRefresh >= REFRESH_MS)) {
    lastRefresh = millis();
    firstRun = false;
    fetchNodeStats();
    drawDashboard();
  }
}

// =====================================================
void drawBoot() {
  tft.fillScreen(COL_BG);
  tft.setTextColor(COL_ACCENT);
  tft.setTextSize(3);
  tft.setCursor(60, 55);
  tft.print("HOMELAB");
  tft.setTextColor(COL_MUTED);
  tft.setTextSize(1);
  tft.setCursor(90, 95);
  tft.print("NODE MONITOR v2.0");
  tft.setCursor(75, 110);
  tft.print("cybersandhu.com");
}

// =====================================================
void connectWiFi() {
  tft.setTextColor(COL_MUTED);
  tft.setTextSize(1);
  tft.setCursor(20, 140);
  tft.print("Connecting to ");
  tft.setTextColor(COL_TEXT);
  tft.print(WIFI_SSID);
  tft.print(" ...");

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {
    delay(500);
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    tft.setTextColor(COL_GREEN);
    tft.setCursor(20, 155);
    tft.print("Connected: ");
    tft.print(WiFi.localIP().toString());
    delay(1500);
  } else {
    tft.setTextColor(COL_RED);
    tft.setCursor(20, 155);
    tft.print("WiFi FAILED");
    delay(5000);
  }
}

// =====================================================
String apiGet(String endpoint) {
  if (WiFi.status() != WL_CONNECTED) return "";

  HTTPClient http;
  String url = "http://" + String(PVE_HOST) + ":" + String(PVE_PORT) + endpoint;

  http.begin(url);
  http.addHeader("Authorization", PVE_TOKEN);
  http.setTimeout(5000);

  int code = http.GET();
  String payload = "";
  if (code == 200) {
    payload = http.getString();
  } else {
    Serial.printf("API error %d on %s\n", code, endpoint.c_str());
  }
  http.end();
  return payload;
}

// =====================================================
void fetchNodeStats() {
  String nodeName = String(NODE_NAMES[currentNode]);

  // --- Node status ---
  String statusResp = apiGet("/api2/json/nodes/" + nodeName + "/status");
  if (statusResp == "") {
    nodeOnline = false;
    return;
  }

  DynamicJsonDocument doc(4096);
  DeserializationError err = deserializeJson(doc, statusResp);
  if (err) { nodeOnline = false; return; }

  nodeOnline = true;

  JsonObject data = doc["data"];
  cpuUsage = data["cpu"].as<float>() * 100.0f;
  ramTotal = data["memory"]["total"].as<float>() / (1024.0f * 1024.0f * 1024.0f);
  ramUsed  = data["memory"]["used"].as<float>()  / (1024.0f * 1024.0f * 1024.0f);
  ramUsage = (ramUsed / ramTotal) * 100.0f;
  netIn    = data["ksm"]["netin"].as<float>()  / 1024.0f;
  netOut   = data["ksm"]["netout"].as<float>() / 1024.0f;

  // Fallback for network from rootfs
  if (netIn == 0 && netOut == 0) {
    netIn  = data["rootfs"]["total"].as<float>() > 0 ? 0 : 0;
  }

  // Store CPU history
  cpuHistory[historyIndex] = cpuUsage;
  historyIndex = (historyIndex + 1) % GRAPH_POINTS;
  if (historyIndex == 0) historyFull = true;

  // --- Count VMs and containers ---
  vmCount = 0;
  ctCount = 0;

  String vmsResp = apiGet("/api2/json/nodes/" + nodeName + "/qemu");
  if (vmsResp != "") {
    DynamicJsonDocument vmDoc(8192);
    if (!deserializeJson(vmDoc, vmsResp)) {
      JsonArray vms = vmDoc["data"].as<JsonArray>();
      for (JsonObject vm : vms) {
        if (String(vm["status"].as<const char*>()) == "running") vmCount++;
      }
    }
  }

  String ctsResp = apiGet("/api2/json/nodes/" + nodeName + "/lxc");
  if (ctsResp != "") {
    DynamicJsonDocument ctDoc(8192);
    if (!deserializeJson(ctDoc, ctsResp)) {
      JsonArray cts = ctDoc["data"].as<JsonArray>();
      for (JsonObject ct : cts) {
        if (String(ct["status"].as<const char*>()) == "running") ctCount++;
      }
    }
  }
}

// =====================================================
uint16_t barColor(float pct) {
  if (pct < 60) return COL_GREEN;
  if (pct < 85) return COL_ORANGE;
  return COL_RED;
}

void drawBar(TFT_eSprite &spr, int x, int y, int w, int h, float pct, uint16_t color) {
  spr.fillRect(x, y, w, h, COL_BARTRACK);
  int fill = (int)((pct / 100.0f) * w);
  if (fill > 0) spr.fillRect(x, y, fill, h, color);
  spr.drawRect(x, y, w, h, COL_MUTED);
}

void drawGraph(TFT_eSprite &spr, int x, int y, int w, int h) {
  spr.fillRect(x, y, w, h, 0x0821);
  spr.drawRect(x, y, w, h, COL_HEADER);

  int points = historyFull ? GRAPH_POINTS : historyIndex;
  if (points < 2) return;

  float stepX = (float)w / (GRAPH_POINTS - 1);

  for (int i = 1; i < points; i++) {
    int idx1 = historyFull ? (historyIndex + i - 1) % GRAPH_POINTS : i - 1;
    int idx2 = historyFull ? (historyIndex + i)     % GRAPH_POINTS : i;

    int x1 = x + (int)((i - 1) * stepX);
    int y1 = y + h - (int)((cpuHistory[idx1] / 100.0f) * h);
    int x2 = x + (int)(i * stepX);
    int y2 = y + h - (int)((cpuHistory[idx2] / 100.0f) * h);

    spr.drawLine(x1, y1, x2, y2, COL_ACCENT);
  }
}

// =====================================================
void drawDashboard() {
  sprite.fillSprite(COL_BG);

  if (!nodeOnline) {
    // --- Offline screen ---
    sprite.setTextColor(COL_RED);
    sprite.setTextSize(2);
    sprite.setCursor(90, 60);
    sprite.print(NODE_NAMES[currentNode]);
    sprite.setTextColor(COL_MUTED);
    sprite.setCursor(110, 90);
    sprite.print("OFFLINE");
    sprite.setCursor(55, 120);
    sprite.setTextSize(1);
    sprite.print("Cannot reach Proxmox API");
    sprite.pushSprite(0, 0);
    return;
  }

  // --- Header ---
  sprite.fillRect(0, 0, 320, 26, COL_HEADER);

  // Node name + status dot
  sprite.fillCircle(14, 13, 5, COL_ONLINE);
  sprite.setTextColor(COL_TEXT);
  sprite.setTextSize(2);
  sprite.setCursor(24, 6);
  sprite.print(NODE_NAMES[currentNode]);

  // IP
  sprite.setTextColor(COL_MUTED);
  sprite.setTextSize(1);
  sprite.setCursor(90, 10);
  sprite.print(NODE_IPS[currentNode]);

  // Nav hint
  sprite.setTextColor(COL_ACCENT);
  sprite.setCursor(230, 4);
  sprite.print("< ");
  sprite.print(currentNode + 1);
  sprite.print("/");
  sprite.print(NODE_COUNT);
  sprite.print(" >");

  // WiFi RSSI
  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(275, 17);
  sprite.print(WiFi.RSSI());
  sprite.print("dB");

  // --- CPU Section ---
  int y = 32;
  sprite.setTextColor(COL_MUTED);
  sprite.setTextSize(1);
  sprite.setCursor(6, y);
  sprite.print("CPU");
  sprite.setTextColor(barColor(cpuUsage));
  sprite.setCursor(35, y);
  char buf[16];
  sprintf(buf, "%.1f%%", cpuUsage);
  sprite.print(buf);

  drawBar(sprite, 6, y + 10, 200, 10, cpuUsage, barColor(cpuUsage));

  // CPU graph (right side)
  drawGraph(sprite, 214, y, 100, 40);
  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(216, y + 32);
  sprite.print("10s history");

  // --- RAM Section ---
  y = 82;
  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(6, y);
  sprite.print("RAM");
  sprite.setTextColor(barColor(ramUsage));
  sprite.setCursor(35, y);
  sprintf(buf, "%.1f%%", ramUsage);
  sprite.print(buf);
  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(80, y);
  sprintf(buf, "%.1f/%.1fGB", ramUsed, ramTotal);
  sprite.print(buf);

  drawBar(sprite, 6, y + 10, 200, 10, ramUsage, barColor(ramUsage));

  // --- Network Section ---
  y = 108;
  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(6, y);
  sprite.print("NET IN:");
  sprite.setTextColor(COL_GREEN);
  sprite.setCursor(55, y);
  if (netIn > 1024) {
    sprintf(buf, "%.1f MB/s", netIn / 1024.0f);
  } else {
    sprintf(buf, "%.0f KB/s", netIn);
  }
  sprite.print(buf);

  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(160, y);
  sprite.print("OUT:");
  sprite.setTextColor(COL_ORANGE);
  sprite.setCursor(183, y);
  if (netOut > 1024) {
    sprintf(buf, "%.1f MB/s", netOut / 1024.0f);
  } else {
    sprintf(buf, "%.0f KB/s", netOut);
  }
  sprite.print(buf);

  // --- VMs and Containers ---
  y = 124;
  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(6, y);
  sprite.print("VMs running:");
  sprite.setTextColor(vmCount > 0 ? COL_GREEN : COL_MUTED);
  sprite.setCursor(90, y);
  sprite.print(vmCount);

  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(110, y);
  sprite.print("CTs running:");
  sprite.setTextColor(ctCount > 0 ? COL_GREEN : COL_MUTED);
  sprite.setCursor(194, y);
  sprite.print(ctCount);

  // --- Footer ---
  sprite.fillRect(0, 158, 320, 12, COL_HEADER);
  sprite.setTextColor(COL_MUTED);
  sprite.setCursor(6, 161);
  sprite.print("Refresh in:");
  int remaining = (REFRESH_MS - (millis() - lastRefresh)) / 1000;
  if (remaining < 0) remaining = 0;
  sprite.setTextColor(remaining < 3 ? COL_ACCENT : COL_MUTED);
  sprite.setCursor(75, 161);
  sprite.print(remaining);
  sprite.print("s");

  sprite.setCursor(200, 161);
  sprite.setTextColor(COL_MUTED);
  sprite.print("BTN0=prev BTN2=next");

  sprite.pushSprite(0, 0);
}
