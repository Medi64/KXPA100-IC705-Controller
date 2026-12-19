#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <atomic>

class CatWifiClient {
public:
  CatWifiClient()
      : _port(0),
        _timeout(1000),
        _socketState(DISCONNECTED),
        _lastConnectAttempt(0),
        _retryCount(0) {}

  CatWifiClient(const String& ssid, const String& password,
                const String& serverIP, uint16_t port, uint16_t timeout)
      : _ssid(ssid),
        _password(password),
        _serverIP(serverIP),
        _port(port),
        _timeout(timeout),
        _socketState(DISCONNECTED),
        _lastConnectAttempt(0),
        _retryCount(0) {}

  void setConfig(const String& ssid, const String& password,
                 const String& serverIP, uint16_t port, uint16_t timeout) {
    _ssid = ssid;
    _password = password;
    _serverIP = serverIP;
    _port = port;
    _timeout = timeout;
  }

  void begin() {
    Serial.println("Starting WiFi...");
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.disconnect(true);
    delay(100);

    // Event callback runs on the ESP32 system event task; only mutate atomic state.
    WiFi.onEvent([this](arduino_event_id_t event, arduino_event_info_t info) {
      (void)info;
      switch (event) {
        case ARDUINO_EVENT_WIFI_STA_GOT_IP:
          Serial.print("WiFi connected, IP: ");
          Serial.println(WiFi.localIP());
          _socketState.store(READY_TO_CONNECT);
          break;

        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
          Serial.println("WiFi disconnected, auto-reconnect active...");
          _socketState.store(DISCONNECTED);
          break;

        default:
          break;
      }
    });

    WiFi.begin(_ssid.c_str(), _password.c_str());
  }

  // Call this regularly from backendTask
  void update() {
    unsigned long now = millis();
    SocketState state = _socketState.load();

    switch (state) {
      case READY_TO_CONNECT:
        if (now - _lastConnectAttempt >= _getBackoffDelay()) {
          _attemptSocketConnect();
        }
        break;

      case CONNECTED:
        if (!_socket.connected()) {
          Serial.println("CAT-Server socket disconnected");
          _socket.stop();
          SocketState expected = CONNECTED;
          _socketState.compare_exchange_strong(expected, READY_TO_CONNECT);
          _retryCount = 0;
          _lastConnectAttempt = now;
        }
        break;

      case DISCONNECTED:
        if (_socket.connected()) {
          _socket.stop();
        }
        _retryCount = 0;
        break;
    }
  }

  bool isConnected() {
    return WiFi.status() == WL_CONNECTED &&
           _socketState.load() == CONNECTED &&
           _socket.connected();
  }

  bool isWifiConnected() const {
    return WiFi.status() == WL_CONNECTED;
  }

  String sendCommand(const char* command) {
    if (!isConnected()) {
      return "";
    }

    // Flush any stale bytes before issuing a new command
    while (_socket.available()) {
      _socket.read();
    }

    _socket.setTimeout(_timeout);
    _socket.print(command);

    String response = _socket.readStringUntil('\n');
    response.trim();

    if (response.length() == 0) {
      Serial.println("CAT command timeout");
      return "";
    }

    return response;
  }

private:
  enum SocketState : uint8_t {
    DISCONNECTED,
    READY_TO_CONNECT,
    CONNECTED
  };

  static constexpr int32_t CONNECT_TIMEOUT_MS = 2000;
  static constexpr unsigned long INITIAL_BACKOFF_MS = 500;
  static constexpr unsigned long MAX_BACKOFF_MS = 30000;
  static constexpr uint8_t MAX_RETRIES = 10;

  String _ssid;
  String _password;
  String _serverIP;
  uint16_t _port;
  uint16_t _timeout;
  WiFiClient _socket;

  std::atomic<SocketState> _socketState;
  unsigned long _lastConnectAttempt;
  uint8_t _retryCount;

  void _attemptSocketConnect() {
    Serial.printf("Attempting CAT-Server connection: %s:%u\n", _serverIP.c_str(), _port);
    _lastConnectAttempt = millis();

    if (_socket.connect(_serverIP.c_str(), _port, CONNECT_TIMEOUT_MS)) {
      SocketState expected = READY_TO_CONNECT;
      if (_socketState.compare_exchange_strong(expected, CONNECTED)) {
        Serial.println("CAT-Server connected");
        _retryCount = 0;
      } else {
        // WiFi dropped while connecting
        _socket.stop();
      }
    } else {
      Serial.println("Socket connect failed/timeout");
      _socket.stop();
      if (_retryCount < MAX_RETRIES) {
        _retryCount++;
      } else {
        Serial.println("Max retries reached, waiting at max backoff...");
      }
    }
  }

  unsigned long _getBackoffDelay() const {
    // Exponential backoff: 500ms, 1s, 2s, 4s, 8s, 16s, max 30s
    uint8_t shift = (_retryCount < 6) ? _retryCount : 6;
    unsigned long backoff = INITIAL_BACKOFF_MS * (1UL << shift);
    return (backoff < MAX_BACKOFF_MS) ? backoff : MAX_BACKOFF_MS;
  }
};
