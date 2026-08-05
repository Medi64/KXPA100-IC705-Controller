#pragma once

#include <Arduino.h>
#include <stdint.h>

struct DeviceConfig {
  String ssid;
  String password;
  String serverIP;
  uint16_t port = 0;
  bool valid() const {
    return ssid.length() > 0 && serverIP.length() > 0 && port > 0;
  }
};
