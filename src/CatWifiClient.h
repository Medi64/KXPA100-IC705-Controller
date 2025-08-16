#pragma once
#include <WiFi.h>

class CatWifiClient {
  //----------------------------------------------------------------------------
  public:
  CatWifiClient(const char* ssid, const char* password,
              const char* serverIP,  uint16_t port, uint16_t timeout)
              : _ssid(ssid), _password(password),
                _serverIP(serverIP), _port(port), _timeout(timeout) {}

  //----------------------------------------------------------------------------  
  bool begin() {
    //Serial.println("Verbinde mit WLAN...");
    unsigned long startTime = millis();

    WiFi.begin(_ssid, _password);
    Serial.print("Verbinde mit WLAN : ");
    
    while (WiFi.status() != WL_CONNECTED && millis() - startTime < _timeout) {
      delay(1000);
      Serial.print(".");
    }
 
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("\nWLAN verbunden");
      Serial.print("IP: ");
      Serial.println(WiFi.localIP());
      return connectSocket();             // Verbinde zum CAT-Server
    } else {
      Serial.println("\nWLAN-Verbindung fehlgeschlagen (Timeout)");
      return false;
    }
  }

  //----------------------------------------------------------------------------
  bool isConnected() {
    return _socket.connected();
    }

  //----------------------------------------------------------------------------
  bool reconnect() {
    _socket.stop();
    return connectSocket();
  }

  //----------------------------------------------------------------------------
  String sendCommand(const char* command) {
    if (!isConnected()) {
      //Serial.println("Socket getrennt, versuche Neuverbindung...");
      if (!reconnect()) {
        //Serial.println("Neuverbindung fehlgeschlagen");
        return "";
      }
    }

    _socket.print(command);
    unsigned long startTime = millis();

    while (!_socket.available() && millis() - startTime < _timeout) {
      delay(10);
    }
    String response;
    while (_socket.available()) {
      response += static_cast<char>(_socket.read());
    }
    return response;
  }

//----------------------------------------------------------------------------  
private:
  const char* _ssid;
  const char* _password;
  const char* _serverIP;
  uint16_t _port;
  uint16_t _timeout;  
  WiFiClient _socket;

  bool connectSocket() {
    Serial.println("Verbinde CAT-Server...");
    constexpr unsigned long retryInterval = 1000;
    unsigned long startTime = millis();

    while (millis() - startTime < _timeout) {
      if (_socket.connect(_serverIP, _port)) {
        Serial.println("CAT-Server verbunden");
        return true;
      } else {
        Serial.println("Socket-Verbindung fehlgeschlagen, neuer Versuch...");
        delay(retryInterval);
      }
    }
    Serial.println("Timeout: CAT-Server konnte nicht verbunden werden");
    return false;
  }
};

