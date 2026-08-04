#include "KXPA100Controller.h"

//-----------------------------------------------------------------------------
// Constants
//-----------------------------------------------------------------------------
static const uint16_t SERIAL_TIMEOUT_MS = 100;
static const uint8_t MAX_RETRIES = 3;

//-----------------------------------------------------------------------------
// Initialize Static Members
//-----------------------------------------------------------------------------

const char* const KXPA100Controller::_modeCmd[] = { "^MDB", "^MDM", "^MDA" };
const char* const KXPA100Controller::_modeStr[] = { "Bypass", "Manual", "Automatic" };

const KXPA100Controller::BandInfo KXPA100Controller::_bandTable[] = {
  {1800000L,   2000000L,   "160m", "^BN00;", "^AN1;"},
  {3500000L,   3800000L,   "80m",  "^BN01;", "^AN1;"},
  {5351500L,   5366500L,   "60m",  "^BN02;", "^AN1;"},
  {7000000L,   7200000L,   "40m",  "^BN03;", "^AN1;"},
  {10100000L,  10150000L,  "30m",  "^BN04;", "^AN1;"},
  {14000000L,  14350000L,  "20m",  "^BN05;", "^AN1;"},
  {18068000L,  18168000L,  "17m",  "^BN06;", "^AN1;"},
  {21000000L,  21450000L,  "15m",  "^BN07;", "^AN1;"},
  {24890000L,  24990000L,  "12m",  "^BN08;", "^AN1;"},
  {28000000L,  29700000L,  "10m",  "^BN09;", "^AN1;"},
  {50000000L,  52000000L,  "6m",   "^BN10;", "^AN2;"}
};

const size_t KXPA100Controller::_bandCount =
  sizeof(KXPA100Controller::_bandTable) /
  sizeof(KXPA100Controller::_bandTable[0]);

//-----------------------------------------------------------------------------
// Constructor
//-----------------------------------------------------------------------------

KXPA100Controller::KXPA100Controller(HardwareSerial& port,
                                     int rxPin,
                                     int txPin,
                                     uint32_t baud,
                                     uint16_t delayComm,
                                     bool inverted)
  : _port(port)
  , _rxPin(rxPin)
  , _txPin(txPin)
  , _baud(baud)
  , _delayComm(delayComm)
  , _inverted(inverted)
{ }

//-----------------------------------------------------------------------------
// Public Methods
//-----------------------------------------------------------------------------

void KXPA100Controller::begin() {
  // Initialize Serial2 with total inverted RX/TX if required
  _port.begin(_baud, SERIAL_8N1, _rxPin, _txPin, _inverted);
  _port.setTimeout(SERIAL_TIMEOUT_MS);
  
  // Flush any garbage from buffer
  while (_port.available()) {
    _port.read();
  }
}

bool KXPA100Controller::checkConnection() {
  String v = txRx("^I;");
  bool ok = v == ("^IKXPA100");
  
  if (!ok) {
    Serial.println("KXPA100 connection check failed");
  }
  
  return ok;
}

static String normalizeResponse(String resp) {
  resp.trim();
  while (resp.endsWith(";")) {
    resp.remove(resp.length() - 1);
    resp.trim();
  }
  while (resp.startsWith("\r") || resp.startsWith("\n")) {
    resp.remove(0, 1);
    resp.trim();
  }
  return resp;
}

static bool stripPrefix(String& value, const char* prefix) {
  if (value.startsWith(prefix)) {
    value = value.substring(strlen(prefix));
    value.trim();
    return true;
  }
  return false;
}

static bool parseInt(const String& value, int& out) {
  char buf[32];
  value.toCharArray(buf, sizeof(buf));
  char* endPtr = nullptr;
  long parsed = strtol(buf, &endPtr, 10);
  if (endPtr == buf) {
    return false;
  }
  out = static_cast<int>(parsed);
  return true;
}

static bool parseFloat(const String& value, float& out) {
  char buf[32];
  value.toCharArray(buf, sizeof(buf));
  char* endPtr = nullptr;
  float parsed = strtof(buf, &endPtr);
  if (endPtr == buf) {
    return false;
  }
  out = parsed;
  return true;
}

static bool copyStringToBuffer(char* dest, size_t len, const char* src) {
  if (src == nullptr) {
    src = "";
  }
  if (len == 0) {
    return false;
  }
  if (strcmp(dest, src) == 0) {
    return false;
  }
  strncpy(dest, src, len);
  dest[len - 1] = '\0';
  return true;
}

bool KXPA100Controller::getSWR(char* out, size_t len) {
  String s = normalizeResponse(txRx("^SW;"));
  if (s.length() == 0) {
    return copyStringToBuffer(out, len, "0.0");
  }
  if (!stripPrefix(s, "^SW")) {
    Serial.print("Invalid SWR response prefix: ");
    Serial.println(s);
    return copyStringToBuffer(out, len, "ERR");
  }

  float swr;
  if (!parseFloat(s, swr)) {
    Serial.print("Unable to parse SWR value: ");
    Serial.println(s);
    return copyStringToBuffer(out, len, "ERR");
  }

  swr /= 10.0f;
  if (swr < 1.0f || swr > 99.9f) {
    Serial.print("Invalid SWR value received: ");
    Serial.println(swr);
    return copyStringToBuffer(out, len, "ERR");
  }

  char formatted[16];
  snprintf(formatted, sizeof(formatted), "%.1f", swr);
  return copyStringToBuffer(out, len, formatted);
}

bool KXPA100Controller::getPower(char* out, size_t len) {
  String p = normalizeResponse(txRx("^PF;"));
  if (p.length() == 0) {
    return copyStringToBuffer(out, len, "0");
  }
  if (!stripPrefix(p, "^PF")) {
    Serial.print("Invalid power response prefix: ");
    Serial.println(p);
    return copyStringToBuffer(out, len, "ERR");
  }

  float pp;
  if (!parseFloat(p, pp)) {
    Serial.print("Unable to parse power value: ");
    Serial.println(p);
    return copyStringToBuffer(out, len, "ERR");
  }

  pp /= 10.0f;
  if (pp < 0.0f || pp > 150.0f) {
    Serial.print("Invalid power value received: ");
    Serial.println(pp);
    return copyStringToBuffer(out, len, "ERR");
  }

  char formatted[16];
  snprintf(formatted, sizeof(formatted), "%.0f", pp);
  return copyStringToBuffer(out, len, formatted);
}

bool KXPA100Controller::getTemperature(char* out, size_t len) {
  String t = normalizeResponse(txRx("^TM;"));
  if (t.length() == 0) {
    return copyStringToBuffer(out, len, "0");
  }
  if (!stripPrefix(t, "^TM")) {
    Serial.print("Invalid temperature response prefix: ");
    Serial.println(t);
    return copyStringToBuffer(out, len, "ERR");
  }

  float tt;
  if (!parseFloat(t, tt)) {
    Serial.print("Unable to parse temperature value: ");
    Serial.println(t);
    return copyStringToBuffer(out, len, "ERR");
  }

  tt /= 10.0f;
  if (tt < -40.0f || tt > 100.0f) {
    Serial.print("Invalid temperature value received: ");
    Serial.println(tt);
    return copyStringToBuffer(out, len, "ERR");
  }

  char formatted[16];
  snprintf(formatted, sizeof(formatted), "%.0f", tt);
  return copyStringToBuffer(out, len, formatted);
}

static String normalizeAntenna(String a) {
  a.trim();
  if (a == "1" || a == "AN1" || a == "^AN1") {
    return "ANT1";
  }
  if (a == "2" || a == "AN2" || a == "^AN2") {
    return "ANT2";
  }
  if (a.startsWith("AN1")) {
    return "ANT1";
  }
  if (a.startsWith("AN2")) {
    return "ANT2";
  }
  return a;
}

bool KXPA100Controller::getAntenna(char* out, size_t len) {
  String a = normalizeResponse(txRx("^AN;"));
  if (a.length() == 0) {
    return copyStringToBuffer(out, len, "?");
  }
  if (!stripPrefix(a, "^AN")) {
    Serial.print("Invalid antenna response prefix: ");
    Serial.println(a);
    return copyStringToBuffer(out, len, "?");
  }
  if (a.length() == 0) {
    return copyStringToBuffer(out, len, "?");
  }
  return copyStringToBuffer(out, len, normalizeAntenna(a).c_str());
}

bool KXPA100Controller::getMode(char* out, size_t len) {
  String m = normalizeResponse(txRx("^MD;"));
  if (m.length() == 0) {
    return copyStringToBuffer(out, len, "Unknown");
  }
  for (int i = 0; i < 3; ++i) {
    if (m == _modeCmd[i]) {
      return copyStringToBuffer(out, len, _modeStr[i]);
    }
  }
  Serial.print("Unknown mode received: ");
  Serial.println(m);
  return copyStringToBuffer(out, len, m.c_str());
}

String KXPA100Controller::setMode(const char* mode) {
  String c = normalizeResponse(txRx(mode));
  if (c.length() == 0) {
    Serial.print("No response for mode command: ");
    Serial.println(mode);
  }
  return c;
}

bool KXPA100Controller::getVoltage(char* out, size_t len) {
  String v = normalizeResponse(txRx("^SV;"));
  if (v.length() == 0) {
    return copyStringToBuffer(out, len, "0.0");
  }

  if (!stripPrefix(v, "^SV")) {
    Serial.print("Invalid voltage response prefix: ");
    Serial.println(v);
    return copyStringToBuffer(out, len, "ERR");
  }

  float vv;
  if (!parseFloat(v, vv)) {
    Serial.print("Unable to parse voltage value: ");
    Serial.println(v);
    return copyStringToBuffer(out, len, "ERR");
  }

  vv /= 1000.0f;
  if (vv < 0.0f || vv > 20.0f) {
    Serial.print("Invalid voltage value received: ");
    Serial.println(vv);
    return copyStringToBuffer(out, len, "ERR");
  }

  char formatted[16];
  snprintf(formatted, sizeof(formatted), "%.1f", vv);
  return copyStringToBuffer(out, len, formatted);
}

bool KXPA100Controller::getFaultCodes(char* out, size_t len) {
  String f = normalizeResponse(txRx("^FL;"));
  if (f.length() == 0) {
    return copyStringToBuffer(out, len, "?");
  }

  if (!stripPrefix(f, "^FL")) {
    Serial.print("Invalid fault code response prefix: ");
    Serial.println(f);
    return copyStringToBuffer(out, len, "?");
  }

  if (f.length() == 0) {
    return copyStringToBuffer(out, len, "OK");
  }

  return copyStringToBuffer(out, len, f.c_str());
}

int KXPA100Controller::getBand() {
  String b = normalizeResponse(txRx("^BN;"));
  if (b.length() == 0) return -1;

  if (!stripPrefix(b, "^BN")) {
    Serial.print("Invalid band response prefix: ");
    Serial.println(b);
    return -1;
  }

  int band;
  if (!parseInt(b, band)) {
    Serial.print("Unable to parse band index: ");
    Serial.println(b);
    return -1;
  }

  if (band < 0 || band >= (int)_bandCount) {
    Serial.print("Invalid band index received: ");
    Serial.println(band);
    return -1;
  }

  return band;
}

const char* KXPA100Controller::getBandName(int index) const {
  if (index < 0 || index >= (int)_bandCount) return "Invalid";
  return _bandTable[index].name;
}

const char* KXPA100Controller::getAntennaCmd(int index) const {
  if (index < 0 || index >= (int)_bandCount) return "";
  return _bandTable[index].antennaCmd;
}

int KXPA100Controller::getBandIndexByFrequency(uint32_t freq) {
  for (size_t i = 0; i < _bandCount; ++i) {
    if (freq >= _bandTable[i].lowerFreq && freq <= _bandTable[i].upperFreq) {
      return i;
    }
  }
  // Frequency not found
  return -1;
}

void KXPA100Controller::setBand(int idx) {
  if (idx < 0 || idx >= (int)_bandCount) {
    Serial.print("setBand: Invalid index ");
    Serial.println(idx);
    return;
  }
  
  // Retry logic for critical commands
  for (uint8_t attempt = 0; attempt < MAX_RETRIES; attempt++) {
    _port.write(_bandTable[idx].bandCmd);           
    delay(_delayComm); 
    _port.write(_bandTable[idx].antennaCmd);
    delay(_delayComm);
    
    // Verify the band was set (optional but recommended)
    int actualBand = getBand();
    if (actualBand == idx) {
      return; // Success
    }
    
    Serial.print("setBand retry ");
    Serial.print(attempt + 1);
    Serial.print("/");
    Serial.println(MAX_RETRIES);
    delay(50); // Small delay before retry
  }
  
  Serial.println("setBand: Failed after retries");
}

//-----------------------------------------------------------------------------
// Private TX/RX with Timeout Handling
//-----------------------------------------------------------------------------

String KXPA100Controller::txRx(const char* cmd) {
  // Check if port is available
  if (!_port) {
    Serial.println("Serial port not available");
    return "";
  }
  
  // Clear any stale data in RX buffer
  while (_port.available()) {
    _port.read();
  }
  
  // Send command
  size_t written = _port.write(cmd);
  if (written != strlen(cmd)) {
    Serial.println("Incomplete command write");
    return "";
  }
  
  delay(_delayComm);
  
  // Read response with timeout (handled by setTimeout)
  String resp = normalizeResponse(_port.readStringUntil(';'));
  
  if (resp.length() == 0) {
    Serial.print("No response for command: ");
    Serial.println(cmd);
    return "";
  }
  
  return resp;
}
