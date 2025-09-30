#include <WiFi.h>
#include <WebServer.h>
#include <WiFiUdp.h>
#include <EEPROM.h>

const char* SSID = "YOUR_WIFI_NAME";
const char* PASS = "YOUR_WIFI_PASSWORD";
const char* WEB_PASSWORD = "CHANGETHISPASSWORD"; // Change this to your desired password

#define LED_PIN 2
#define EEPROM_SIZE 1024
#define MAX_DEVICES 20

WebServer server(80);
WiFiUDP udp;

struct Device {
  char name[32];
  char mac[18];
  bool active;
};

Device devices[MAX_DEVICES];
int deviceCount = 0;

// Session token for web authentication (single-user). 64 hex chars (256 bits entropy)
char sessionToken[65] = {0};

// Forward declarations for new auth helpers
void generateSessionToken();
bool constantTimeEquals(const char* a, const char* b);


// WiFi connection with LED status (from HelloWorldPage.ino)
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(SSID, PASS);

  unsigned long start = millis();
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW); // off until connected

  // Wait up to ~15s for connection, blink while trying
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    digitalWrite(LED_PIN, HIGH); delay(100);
    digitalWrite(LED_PIN, LOW);  delay(400);
  }

  // Set LED state based on result
  digitalWrite(LED_PIN, WiFi.status()==WL_CONNECTED ? HIGH : LOW);
}

// Calculate broadcast IP from current network
IPAddress getBroadcastIP() {
  IPAddress ip = WiFi.localIP();
  IPAddress subnet = WiFi.subnetMask();
  IPAddress broadcast;
  
  for (int i = 0; i < 4; i++) {
    broadcast[i] = ip[i] | (~subnet[i]);
  }
  return broadcast;
}

// Send Wake-on-LAN magic packet
void sendWOL(const char* macAddress) {
  byte mac[6];
  
  // Parse MAC address string to bytes
  for (int i = 0; i < 6; i++) {
    mac[i] = strtol(&macAddress[i*3], NULL, 16);
  }
  
  // Create magic packet: 6 bytes of 0xFF + 16 repetitions of MAC
  byte packet[102];
  
  // 6 bytes of 0xFF
  for (int i = 0; i < 6; i++) {
    packet[i] = 0xFF;
  }
  
  // 16 repetitions of MAC address
  for (int i = 0; i < 16; i++) {
    for (int j = 0; j < 6; j++) {
      packet[6 + i*6 + j] = mac[j];
    }
  }
  
  // Send packet to broadcast address
  IPAddress broadcast = getBroadcastIP();
  udp.beginPacket(broadcast, 9); // Port 9 for WOL
  udp.write(packet, sizeof(packet));
  udp.endPacket();
  
}

// Check if user is authenticated via cookie
bool isAuthenticated() {
  if (sessionToken[0] == '\0') { // no active session
    return false;
  }

  String cookie;
  if (server.hasHeader("Cookie")) {
    cookie = server.header("Cookie");
  } else {
    // Fallback iteration if direct lookup failed
    for (int i = 0; i < server.headers(); i++) {
      if (server.headerName(i).equalsIgnoreCase("Cookie")) {
        cookie = server.header(i);
        break;
      }
    }
  }

  if (cookie.length() == 0) {
    return false;
  }

  int pos = cookie.indexOf("sid=");
  if (pos < 0) {
    return false; // no sid token
  }
  int start = pos + 4; // skip 'sid='
  int end = cookie.indexOf(';', start);
  String token = (end == -1) ? cookie.substring(start) : cookie.substring(start, end);
  token.trim();
  if (token.length() != 64) {
    return false; // wrong length
  }
  // Constant-time compare
  return constantTimeEquals(token.c_str(), sessionToken);
}

// Login page handler
void handleRoot() {
  String error = "";
  if (server.hasArg("error")) {
    error = "<p style='color:red;'>Invalid password!</p>";
  }
  
  String html = 
    "<!DOCTYPE html>"
    "<html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Wake-on-LAN Login</title>"
    "<style>"
    "body{font-family:Arial,sans-serif;max-width:400px;margin:50px auto;padding:20px;background:#f5f5f5;}"
    ".container{background:white;padding:30px;border-radius:8px;box-shadow:0 2px 10px rgba(0,0,0,0.1);}"
    "h1{color:#333;text-align:center;margin-bottom:30px;}"
    "input{width:100%;padding:12px;margin:10px 0;border:1px solid #ddd;border-radius:4px;box-sizing:border-box;}"
    "button{background:#007cba;color:white;padding:12px 20px;border:none;border-radius:4px;cursor:pointer;width:100%;font-size:16px;}"
    "button:hover{background:#005a87;}"
    "</style></head>"
    "<body><div class='container'><h1>Wake-on-LAN Controller</h1>" + error +
    "<form method='POST' action='/login'>"
    "<input type='password' name='password' placeholder='Enter password' required>"
    "<button type='submit'>Login</button>"
    "</form></div></body></html>";
  
  server.send(200, "text/html", html);
}

// Constant-time password comparison to avoid timing leaks (overkill but safe)
bool passwordsMatch(const String &a, const char* b) {
  size_t lenA = a.length();
  size_t lenB = strlen(b);
  if (lenA != lenB) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < lenA; i++) {
    diff |= (uint8_t)(a[i] ^ b[i]);
  }
  return diff == 0;
}

// Handle login form submission
void handleLogin() {
  if (server.hasArg("password") && passwordsMatch(server.arg("password"), WEB_PASSWORD)) {
    generateSessionToken();
    String cookie = String("sid=") + sessionToken + "; Path=/; Max-Age=3600; HttpOnly; SameSite=Strict";
    server.sendHeader("Set-Cookie", cookie);
    server.sendHeader("Location", "/dashboard");
    server.send(302, "text/plain", "Redirecting");
  } else {
    server.sendHeader("Location", "/?error=1");
    server.send(302, "text/plain", "Invalid");
  }
}

// Dashboard page with device table
void handleDashboard() {
  if (!isAuthenticated()) {
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "Not authenticated");
    return;
  }
  
  String html = 
    "<!DOCTYPE html>"
    "<html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Wake-on-LAN Dashboard</title>"
    "<style>"
    "body{font-family:Arial,sans-serif;margin:20px;background:#f5f5f5;}"
    ".container{max-width:800px;margin:0 auto;background:white;padding:20px;border-radius:8px;box-shadow:0 2px 10px rgba(0,0,0,0.1);}"
    "h1{color:#333;text-align:center;}"
    "table{width:100%;border-collapse:collapse;margin:20px 0;}"
    "th,td{padding:12px;text-align:left;border-bottom:1px solid #ddd;}"
    "th{background:#f8f9fa;font-weight:bold;}"
    "button{background:#28a745;color:white;padding:8px 16px;border:none;border-radius:4px;cursor:pointer;}"
    "button:hover{background:#218838;}"
    ".add-form{margin-top:20px;padding:20px;background:#f8f9fa;border-radius:4px;}"
    ".add-form input{width:200px;padding:8px;margin:5px;border:1px solid #ddd;border-radius:4px;}"
    ".logout{float:right;background:#dc3545;}"
    ".logout:hover{background:#c82333;}"
    "</style></head>"
    "<body><div class='container'>"
    "<h1>Wake-on-LAN Dashboard <a href='/logout'><button class='logout'>Logout</button></a></h1>"
    "<p>Network IP: " + WiFi.localIP().toString() + " | Broadcast: " + getBroadcastIP().toString() + "</p>";
  
  // Device table
  html += "<table><tr><th>Device Name</th><th>MAC Address</th><th>Action</th></tr>";
  
  for (int i = 0; i < deviceCount; i++) {
    if (devices[i].active) {
      html += "<tr><td>" + String(devices[i].name) + "</td>";
      html += "<td>" + String(devices[i].mac) + "</td>";
      html += "<td><button onclick=\"wakeDevice('" + String(devices[i].mac) + "')\">Wake</button> ";
      html += "<button onclick=\"removeDevice(" + String(i) + ")\" style='background:#dc3545;'>Remove</button></td></tr>";
    }
  }
  
  html += "</table>";
  
  // Add device form
  html += 
    "<div class='add-form'><h3>Add New Device</h3>"
    "<form method='POST' action='/add-device'>"
    "<input type='text' name='name' placeholder='Device Name' required> "
    "<input type='text' name='mac' placeholder='MAC Address (XX:XX:XX:XX:XX:XX)' pattern='[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}' required> "
    "<button type='submit'>Add Device</button>"
    "</form></div>";
  
  // JavaScript for AJAX calls
  html += 
    "<script>"
    "function wakeDevice(mac) {"
    "  var xhr = new XMLHttpRequest();"
    "  xhr.open('POST', '/wake?mac=' + encodeURIComponent(mac), true);"
    "  xhr.onreadystatechange = function() {"
    "    if (xhr.readyState === 4) {"
    "      if (xhr.status === 200) {"
    "        alert('Wake-on-LAN packet sent to ' + mac);"
    "      } else {"
    "        alert('Error sending WOL packet');"
    "      }"
    "    }"
    "  };"
    "  xhr.send();"
    "}"
    "function removeDevice(index) {"
    "  if(confirm('Remove this device?')) {"
    "    var xhr = new XMLHttpRequest();"
    "    xhr.open('POST', '/remove-device?index=' + index, true);"
    "    xhr.onreadystatechange = function() {"
    "      if (xhr.readyState === 4) {"
    "        location.reload();"
    "      }"
    "    };"
    "    xhr.send();"
    "  }"
    "}"
    "</script></div></body></html>";
  
  server.send(200, "text/html", html);
}

// Handle adding new device
void handleAddDevice() {
  if (!isAuthenticated()) {
    server.send(401, "text/plain", "Unauthorized");
    return;
  }
  
  if (server.hasArg("name") && server.hasArg("mac") && deviceCount < MAX_DEVICES) {
    String name = server.arg("name");
    String mac = server.arg("mac");
    
    // Validate MAC address format
    if (mac.length() == 17 && mac.charAt(2) == ':' && mac.charAt(5) == ':') {
      strncpy(devices[deviceCount].name, name.c_str(), 31);
      devices[deviceCount].name[31] = '\0';
      strncpy(devices[deviceCount].mac, mac.c_str(), 17);
      devices[deviceCount].mac[17] = '\0';
      devices[deviceCount].active = true;
      deviceCount++;
      saveDevicesToEEPROM();
    }
  }
  
  server.sendHeader("Location", "/dashboard");
  server.send(302, "text/plain", "");
}

// Handle device removal
void handleRemoveDevice() {
  if (!isAuthenticated()) {
    server.send(401, "text/plain", "Unauthorized");
    return;
  }
  
  if (server.hasArg("index")) {
    int index = server.arg("index").toInt();
    if (index >= 0 && index < deviceCount) {
      devices[index].active = false;
      saveDevicesToEEPROM();
    }
  }
  
  server.send(200, "text/plain", "OK");
}

// Handle wake-on-LAN request
void handleWake() {
  if (!isAuthenticated()) {
    server.send(401, "text/plain", "Unauthorized");
    return;
  }
  
  if (server.hasArg("mac")) {
    String mac = server.arg("mac");
    sendWOL(mac.c_str());
    server.send(200, "text/plain", "WOL packet sent");
  } else {
    server.send(400, "text/plain", "MAC address required");
  }
}

// Handle logout
void handleLogout() {
  // Invalidate current session token
  sessionToken[0] = '\0';
  server.sendHeader("Set-Cookie", "sid=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}


// Save devices to EEPROM
void saveDevicesToEEPROM() {
  EEPROM.write(0, deviceCount);
  int addr = 1;
  
  for (int i = 0; i < MAX_DEVICES; i++) {
    EEPROM.put(addr, devices[i]);
    addr += sizeof(Device);
  }
  EEPROM.commit();
}

// Load devices from EEPROM
void loadDevicesFromEEPROM() {
  deviceCount = EEPROM.read(0);
  if (deviceCount > MAX_DEVICES) deviceCount = 0;
  
  int addr = 1;
  for (int i = 0; i < MAX_DEVICES; i++) {
    EEPROM.get(addr, devices[i]);
    addr += sizeof(Device);
  }
  
}

// Add at top-level (after globals) a header keys array if not present
#ifndef HEADER_KEYS_DECLARED
#define HEADER_KEYS_DECLARED
const char* headerKeys[] = {"Cookie", "User-Agent"};
const size_t headerKeysCount = sizeof(headerKeys)/sizeof(char*);
#endif

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  EEPROM.begin(EEPROM_SIZE);
  loadDevicesFromEEPROM();
  connectWiFi();
  if (WiFi.status() == WL_CONNECTED) {
    // Collect listed headers for each request BEFORE defining routes / beginning server
    server.collectHeaders(headerKeys, headerKeysCount);
    
    // Set up web server routes
    server.on("/", handleRoot);
    server.on("/login", HTTP_POST, handleLogin);
    server.on("/dashboard", handleDashboard);
    server.on("/add-device", HTTP_POST, handleAddDevice);
    server.on("/remove-device", HTTP_POST, handleRemoveDevice);
    server.on("/wake", HTTP_POST, handleWake);
    server.on("/logout", handleLogout);
  // Debug route removed for production cleanliness
    
    server.begin();
  } 
}

void loop() {
  // Keep serving if connected
  if (WiFi.status() == WL_CONNECTED) {
    server.handleClient();
  } else {
    // Retry Wi-Fi every 5 seconds if disconnected
    static unsigned long last = 0;
    if (millis() - last > 5000) {
      last = millis();
      connectWiFi();
      
      // Restart server if reconnected
      if (WiFi.status() == WL_CONNECTED) {
        server.begin();
      }
    }
  }
}

// -------------------- New Auth Helpers --------------------
void generateSessionToken() {
  // 32 random bytes -> 64 hex characters
  static const char hex[] = "0123456789abcdef";
  for (int i = 0; i < 32; i++) {
    uint8_t b = (uint8_t)(esp_random() & 0xFF);
    sessionToken[i*2]     = hex[b >> 4];
    sessionToken[i*2 + 1] = hex[b & 0x0F];
  }
  sessionToken[64] = '\0';
}

bool constantTimeEquals(const char* a, const char* b) {
  size_t lenA = strlen(a);
  size_t lenB = strlen(b);
  if (lenA != lenB) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < lenA; i++) {
    diff |= (uint8_t)(a[i] ^ b[i]);
  }
  return diff == 0;
}