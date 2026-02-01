#pragma once
#include <WiFi.h>

class CatWifiClient {
public:
  CatWifiClient(const char* ssid, const char* password,
                const char* serverIP, uint16_t port, uint16_t timeout)
      : _ssid(ssid), _password(password),
        _serverIP(serverIP), _port(port), _timeout(timeout) {}

  void begin() {
    Serial.println("Starting WiFi...");
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true);
    delay(100);

    WiFi.begin(_ssid, _password);

    // Event Callback
    WiFi.onEvent([this](arduino_event_id_t event, arduino_event_info_t info) {
      switch (event) {
        case ARDUINO_EVENT_WIFI_STA_GOT_IP:
          Serial.print("WiFi connected, IP: ");
          Serial.println(WiFi.localIP());
          connectSocket();
          break;

        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
          Serial.println("WiFi disconnected, trying to reconnect...");
          WiFi.begin(_ssid, _password);
          break;
      }
    });
  }

  bool isConnected() {
    return WiFi.status() == WL_CONNECTED && _socket.connected();
  }

  String sendCommand(const char* command) {
    if (!isConnected()) {
      Serial.println("Not connected, trying to reconnect...");
      reconnect();
      if (!isConnected()) return "";
    }

    _socket.print(command);

    unsigned long startTime = millis();
    // Wait for data availability
    while (!_socket.available() && millis() - startTime < _timeout) {
      delay(10);
    }

    String response;
    while (_socket.available()) {
      response += static_cast<char>(_socket.read());
    }
    return response;
  }

private:
  const char* _ssid;
  const char* _password;
  const char* _serverIP;
  uint16_t _port;
  uint16_t _timeout;
  WiFiClient _socket;

  void reconnect() {
    if (_socket.connected()) {
      _socket.stop();
      delay(50);
    }
    connectSocket();
  }

  void connectSocket() {
    Serial.println("Connecting to CAT-Server...");
    unsigned long backoff = 500;
    unsigned long startTime = millis();

    while (millis() - startTime < _timeout) {
      if (_socket.connect(_serverIP, _port)) {
        Serial.println("CAT-Server connected");
        return;
      } else {
        Serial.println("Socket failed, retrying...");
        _socket.stop();
        delay(backoff);
        backoff = min(backoff * 2, (unsigned long)5000);
      }
    }
    Serial.println("Timeout: CAT-Server unreachable");
  }
};