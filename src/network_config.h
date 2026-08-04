#pragma once

#include <stdint.h>

struct NetworkConfig {
  const char* ssid;
  const char* password;
  const char* serverIP;
  uint16_t port;
  uint16_t timeoutMs;
};
