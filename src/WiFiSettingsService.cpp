#include "WiFiSettingsService.h"
#include "WiFiStatus.h"
#include <LittleFS.h>
#include <ESPmDNS.h>
WiFiSettingsService::WiFiSettingsService(AsyncWebServer* server) : _server(server), _lastConnectionAttempt(0) {
  // Don't do anything in constructor - all initialization in begin()
  // Route registration moved to begin() to avoid issues during global construction
}

void WiFiSettingsService::begin() {
  // Set up HTTP route to handle WiFi settings requests
  _server->on(WIFI_SETTINGS_SERVICE_PATH, HTTP_GET, [this](AsyncWebServerRequest* request) {
    handleSettingsRequest(request);
  });
  
  // POST handler to save WiFi settings
  _server->on(WIFI_SETTINGS_SERVICE_PATH, HTTP_POST,
    [](AsyncWebServerRequest* request) {},  // No upload handler
    nullptr,
    [this](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      handleSaveSettingsRequest(request, data, len);
    }
  );
  
  // CORS preflight
  _server->on(WIFI_SETTINGS_SERVICE_PATH, HTTP_OPTIONS, [](AsyncWebServerRequest* request) {
    request->send(204);
  });
  
  // WiFi is already initialized by main.cpp (AP mode)
  // Just load settings and set up event handlers
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  
  // Load settings after LittleFS is mounted
  loadSettings();
  
  // The setup AP and the station connection are both driven by manageSTA() from
  // loop(), so begin() never blocks and there is only one place that starts them.
}

void WiFiSettingsService::loop() {
  if (_isScanning) return;

  unsigned long currentMillis = millis();
  if (!_lastConnectionAttempt || (currentMillis - _lastConnectionAttempt) >= WIFI_RECONNECTION_DELAY) {
    _lastConnectionAttempt = currentMillis ? currentMillis : 1;
    manageSTA();
  }
}

void WiFiSettingsService::WiFiSettings::fromJson(JsonObject& root) {
  ssid = root["ssid"] | ssid;
  password = root["password"] | password;
  hostname = root["hostname"] | WiFi.getHostname();
  staticIPConfig = root["static_ip_config"] | false;

  // Use JsonUtils to read IP addresses
  JsonUtils::readIP(root, "local_ip", localIP);
  JsonUtils::readIP(root, "gateway_ip", gatewayIP);
  JsonUtils::readIP(root, "subnet_mask", subnetMask);
  JsonUtils::readIP(root, "dns_ip_1", dnsIP1);
  JsonUtils::readIP(root, "dns_ip_2", dnsIP2);
}

void WiFiSettingsService::WiFiSettings::toJson(JsonObject& root) const {
  root["ssid"] = ssid;
  root["password"] = password;
  root["hostname"] = hostname;
  root["static_ip_config"] = staticIPConfig;
   JsonUtils::writeIP(root, "local_ip", localIP);
  JsonUtils::writeIP(root, "gateway_ip", gatewayIP);
  JsonUtils::writeIP(root, "subnet_mask", subnetMask);
  JsonUtils::writeIP(root, "dns_ip_1", dnsIP1);
  JsonUtils::writeIP(root, "dns_ip_2", dnsIP2);
}

void WiFiSettingsService::loadSettings() {
  // LittleFS should already be mounted by main.cpp, just check if file exists
  // Try to load from LittleFS
  if (LittleFS.exists(WIFI_SETTINGS_FILE)) {
    File file = LittleFS.open(WIFI_SETTINGS_FILE, "r");
    if (file && file.size() > 0) {
      DynamicJsonDocument doc(1024);
      DeserializationError error = deserializeJson(doc, file);
      file.close();
      if (!error && doc.is<JsonObject>()) {
        JsonObject root = doc.as<JsonObject>();
        _settings.fromJson(root);
        return;
      }
    }
  }
  
  // Default: empty (will trigger AP mode)
  _settings.ssid = "";
  _settings.password = "";
  _settings.hostname = "NeuroGrow";
  _settings.staticIPConfig = false;
}

void WiFiSettingsService::saveSettings() {
  // Ensure /config directory exists
  if (!LittleFS.exists("/config")) {
    File test = LittleFS.open("/config/.keep", "w");
    if (test) { test.close(); LittleFS.remove("/config/.keep"); }
  }
  
  DynamicJsonDocument doc(1024);
  JsonObject root = doc.to<JsonObject>();
  _settings.toJson(root);
  
  File file = LittleFS.open(WIFI_SETTINGS_FILE, "w");
  if (file) {
    serializeJson(root, file);
    file.close();
    Serial.println("WiFi settings saved");
  } else {
    Serial.println("Failed to save WiFi settings - file open failed");
  }
}

void WiFiSettingsService::reconfigureWiFiConnection() {
  // Drop the old connection (radio stays on, so the setup AP survives) and let
  // the next loop() start a fresh attempt with the new settings.
  WiFi.disconnect(false);
  _wasConnected = false;
  _lastBegin = 0;
  _lastConnectionAttempt = 0;
}

void WiFiSettingsService::startSetupAP() {
  if (_apRunning) return;

  if (WiFi.getMode() != WIFI_AP_STA) {
    WiFi.mode(WIFI_AP_STA);
    delay(100);
  }

  // Name the AP after the last 4 MAC digits so several units can be told apart
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  String apSSID = "NeuroGrow-" + mac.substring(mac.length() - 4);

  if (!WiFi.softAP(apSSID.c_str(), "setup12345678", 1, 0, 4)) {
    Serial.println("Setup AP failed to start, will retry");
    return;
  }
  delay(200);  // the AP interface must be up before its IP can be set
  IPAddress apIP(192, 168, 4, 1);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  _apRunning = true;
  Serial.printf("Setup AP: %s at %s\n", apSSID.c_str(), WiFi.softAPIP().toString().c_str());
}

void WiFiSettingsService::manageSTA() {
  unsigned long now = millis();

  if (WiFi.isConnected()) {
    if (!_wasConnected) {
      _wasConnected = true;
      _connectedSince = now;
      Serial.printf("WiFi connected: %s\n", WiFi.localIP().toString().c_str());
      // mDNS must be restarted whenever the station gets a new address
      MDNS.end();
      String host = _settings.hostname.isEmpty() ? String("neurogrow") : _settings.hostname;
      if (MDNS.begin(host.c_str())) MDNS.addService("http", "tcp", 80);
    }
    // Leave the AP up briefly so the setup page can still show the new address
    if (_apRunning && now - _connectedSince >= WIFI_AP_LINGER) {
      WiFi.softAPdisconnect(true);
      _apRunning = false;
    }
    return;
  }

  if (_wasConnected) {
    _wasConnected = false;
    Serial.println("WiFi connection lost");
  }

  // Not connected: always keep a way in, with or without saved credentials
  startSetupAP();
  if (_settings.ssid.isEmpty()) return;

  // WiFi.begin() restarts the handshake, so give each attempt time to finish.
  if (_lastBegin && now - _lastBegin < WIFI_CONNECT_TIMEOUT) return;
  _lastBegin = now;

  WiFi.setHostname(_settings.hostname.isEmpty() ? "NeuroGrow" : _settings.hostname.c_str());
  if (_settings.staticIPConfig) {
    WiFi.config(_settings.localIP, _settings.gatewayIP, _settings.subnetMask, _settings.dnsIP1, _settings.dnsIP2);
  }
  Serial.println("Connecting to WiFi: " + _settings.ssid);
  WiFi.begin(_settings.ssid.c_str(), _settings.password.c_str());
}

void WiFiSettingsService::handleSettingsRequest(AsyncWebServerRequest* request) {
  DynamicJsonDocument jsonDoc(1024);
  JsonObject root = jsonDoc.to<JsonObject>();
  _settings.toJson(root);
  String response;
  serializeJson(jsonDoc, response);
  request->send(200, "application/json", response);
}

void WiFiSettingsService::handleSaveSettingsRequest(AsyncWebServerRequest* request, uint8_t* data, size_t len) {
  DynamicJsonDocument jsonDoc(1024);
  DeserializationError error = deserializeJson(jsonDoc, (char*)data, len);
  
  if (error) {
    request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"Invalid JSON\"}");
    return;
  }
  
  if (!jsonDoc.is<JsonObject>()) {
    request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"Invalid JSON structure\"}");
    return;
  }
  
  JsonObject root = jsonDoc.as<JsonObject>();
  
  // Update settings from JSON
  _settings.fromJson(root);
  
  // Save to file
  saveSettings();
  
  // Reconfigure WiFi connection
  reconfigureWiFiConnection();
  
  // Force immediate connection attempt
  _lastConnectionAttempt = 0;
  
  // Return updated settings
  DynamicJsonDocument responseDoc(1024);
  JsonObject responseRoot = responseDoc.to<JsonObject>();
  _settings.toJson(responseRoot);
  String response;
  serializeJson(responseDoc, response);
  request->send(200, "application/json", response);
}
