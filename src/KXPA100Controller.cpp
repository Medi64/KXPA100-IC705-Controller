#include "KXPA100Controller.h"

//-----------------------------------------------------------------------------
// Constants
//-----------------------------------------------------------------------------
static constexpr uint16_t SERIAL_TIMEOUT_MS = 100;
static constexpr uint8_t MAX_RETRIES = 3;

//-----------------------------------------------------------------------------
// Static Members
//-----------------------------------------------------------------------------

const char* const KXPA100Controller::_modeCmd[] = { "^MDB", "^MDM", "^MDA" };
const char* const KXPA100Controller::_modeStr[] = { "Bypass", "Manual", "Automatic" };

const KXPA100Controller::BandInfo KXPA100Controller::_bandTable[] = {
  {1800000UL,  2000000UL,  "160m", "^BN00;", "^AN1;"},
  {3500000UL,  3800000UL,  "80m",  "^BN01;", "^AN1;"},
  {5351500UL,  5366500UL,  "60m",  "^BN02;", "^AN1;"},
  {7000000UL,  7200000UL,  "40m",  "^BN03;", "^AN1;"},
  {10100000UL, 10150000UL, "30m",  "^BN04;", "^AN1;"},
  {14000000UL, 14350000UL, "20m",  "^BN05;", "^AN1;"},
  {18068000UL, 18168000UL, "17m",  "^BN06;", "^AN1;"},
  {21000000UL, 21450000UL, "15m",  "^BN07;", "^AN1;"},
  {24890000UL, 24990000UL, "12m",  "^BN08;", "^AN1;"},
  {28000000UL, 29700000UL, "10m",  "^BN09;", "^AN1;"},
  {50000000UL, 52000000UL, "6m",   "^BN10;", "^AN2;"}
};

const size_t KXPA100Controller::_bandCount =
  sizeof(KXPA100Controller::_bandTable) /
  sizeof(KXPA100Controller::_bandTable[0]);

//-----------------------------------------------------------------------------
// Internal Parsing Helpers
//-----------------------------------------------------------------------------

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

static String normalizeAntenna(String a) {
  a.trim();
  if (a == "1" || a == "AN1" || a == "^AN1" || a.startsWith("AN1")) {
    return "ANT1";
  }
  if (a == "2" || a == "AN2" || a == "^AN2" || a.startsWith("AN2")) {
    return "ANT2";
  }
  return a;
}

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
  _port.begin(_baud, SERIAL_8N1, _rxPin, _txPin, _inverted);
  _port.setTimeout(SERIAL_TIMEOUT_MS);

  while (_port.available()) {
    _port.read();
  }
}

bool KXPA100Controller::checkConnection() {
  String v = txRx("^I;");
  bool ok = (v == "^IKXPA100");

  if (!ok) {
    Serial.println("KXPA100 connection check failed");
  }

  return ok;
}

String KXPA100Controller::getSWR() {
  return getScaledValue("^SW;", "^SW", 10.0f, 1.0f, 99.9f, 1);
}

String KXPA100Controller::getPower() {
  return getScaledValue("^PF;", "^PF", 10.0f, 0.0f, 150.0f, 0);
}

String KXPA100Controller::getTemperature() {
  return getScaledValue("^TM;", "^TM", 10.0f, -40.0f, 100.0f, 0);
}

String KXPA100Controller::getVoltage() {
  return getScaledValue("^SV;", "^SV", 1000.0f, 0.0f, 20.0f, 1);
}

String KXPA100Controller::getAntenna() {
  String a = txRx("^AN;");
  if (a.length() == 0) return "?";
  if (!stripPrefix(a, "^AN")) {
    Serial.print("Invalid antenna response prefix: ");
    Serial.println(a);
    return "?";
  }
  if (a.length() == 0) {
    return "?";
  }
  return normalizeAntenna(a);
}

String KXPA100Controller::getMode() {
  String m = txRx("^MD;");
  if (m.length() == 0) return "Unknown";
  for (int i = 0; i < 3; ++i) {
    if (m == _modeCmd[i]) return _modeStr[i];
  }
  Serial.print("Unknown mode received: ");
  Serial.println(m);
  return m;
}

String KXPA100Controller::setMode(const char* mode) {
  String c = txRx(mode);
  if (c.length() == 0) {
    Serial.print("No response for mode command: ");
    Serial.println(mode);
  }
  return c;
}

String KXPA100Controller::getFaultCodes() {
  String f = txRx("^FL;");
  if (f.length() == 0) return "?";

  if (!stripPrefix(f, "^FL")) {
    Serial.print("Invalid fault code response prefix: ");
    Serial.println(f);
    return "?";
  }

  if (f.length() == 0) {
    return "OK";
  }

  return f;
}

int KXPA100Controller::getBand() {
  String b = txRx("^BN;");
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

  if (band < 0 || band >= static_cast<int>(_bandCount)) {
    Serial.print("Invalid band index received: ");
    Serial.println(band);
    return -1;
  }

  return band;
}

const char* KXPA100Controller::getBandName(int index) const {
  if (index < 0 || index >= static_cast<int>(_bandCount)) return "Invalid";
  return _bandTable[index].name;
}

int KXPA100Controller::getBandIndexByFrequency(uint32_t freq) const {
  for (size_t i = 0; i < _bandCount; ++i) {
    if (freq >= _bandTable[i].lowerFreq && freq <= _bandTable[i].upperFreq) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

void KXPA100Controller::setBand(int idx) {
  if (idx < 0 || idx >= static_cast<int>(_bandCount)) {
    Serial.print("setBand: Invalid index ");
    Serial.println(idx);
    return;
  }

  for (uint8_t attempt = 0; attempt < MAX_RETRIES; attempt++) {
    _port.write(_bandTable[idx].bandCmd);
    delay(_delayComm);
    _port.write(_bandTable[idx].antennaCmd);
    delay(_delayComm);

    if (getBand() == idx) {
      return;
    }

    Serial.print("setBand retry ");
    Serial.print(attempt + 1);
    Serial.print("/");
    Serial.println(MAX_RETRIES);
    delay(50);
  }

  Serial.println("setBand: Failed after retries");
}

//-----------------------------------------------------------------------------
// Private Helpers
//-----------------------------------------------------------------------------

String KXPA100Controller::getScaledValue(const char* cmd,
                                         const char* prefix,
                                         float divisor,
                                         float minVal,
                                         float maxVal,
                                         unsigned int decimals,
                                         const char* emptyFallback) {
  String resp = txRx(cmd);
  if (resp.length() == 0) {
    return emptyFallback;
  }

  if (!stripPrefix(resp, prefix)) {
    Serial.printf("Invalid response prefix for %s: %s\n", cmd, resp.c_str());
    return "ERR";
  }

  float val;
  if (!parseFloat(resp, val)) {
    Serial.printf("Unable to parse value for %s: %s\n", cmd, resp.c_str());
    return "ERR";
  }

  val /= divisor;
  if (val < minVal || val > maxVal) {
    Serial.printf("Out-of-range value for %s: %.2f\n", cmd, val);
    return "ERR";
  }

  return String(val, decimals);
}

String KXPA100Controller::txRx(const char* cmd) {
  if (!_port) {
    Serial.println("Serial port not available");
    return "";
  }

  while (_port.available()) {
    _port.read();
  }

  size_t written = _port.write(cmd);
  if (written != strlen(cmd)) {
    Serial.println("Incomplete command write");
    return "";
  }

  delay(_delayComm);

  String resp = normalizeResponse(_port.readStringUntil(';'));
  if (resp.length() == 0) {
    Serial.print("No response for command: ");
    Serial.println(cmd);
    return "";
  }

  return resp;
}
