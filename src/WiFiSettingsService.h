#ifndef WiFiSettingsService_h
#define WiFiSettingsService_h

#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <IPUtils.h>
#include <JsonUtils.h>

#define WIFI_SETTINGS_FILE "/config/wifiSettings.json"
#define WIFI_SETTINGS_SERVICE_PATH "/api/wifiSettings"
#define WIFI_RECONNECTION_DELAY 5000
#define WIFI_CONNECT_TIMEOUT 20000   // time allowed for one connection attempt
#define WIFI_AP_LINGER 120000        // keep the setup AP this long after connecting

class WiFiSettingsService {
 public:

  WiFiSettingsService(AsyncWebServer* server);
  void begin();
  void loop();

 private:
   bool _isScanning = false; // Add this line
  struct WiFiSettings {
    String ssid;
    String password;
    String hostname;
    bool staticIPConfig;
    IPAddress localIP;
    IPAddress gatewayIP;
    IPAddress subnetMask;
    IPAddress dnsIP1;
    IPAddress dnsIP2;

    // Load settings from JSON
    void fromJson(JsonObject& root);
    // Save settings to JSON
    void toJson(JsonObject& root) const;
  };

  WiFiSettings _settings;
  AsyncWebServer* _server;
  unsigned long _lastConnectionAttempt;
  unsigned long _lastBegin = 0;
  unsigned long _connectedSince = 0;
  bool _apRunning = false;
  bool _wasConnected = false;
  void loadSettings();
  void saveSettings();
  void reconfigureWiFiConnection();
  void startSetupAP();
  void manageSTA();
  void handleSettingsRequest(AsyncWebServerRequest* request);
  void handleSaveSettingsRequest(AsyncWebServerRequest* request, uint8_t* data, size_t len);
};

#endif  // end WiFiSettingsService_h
