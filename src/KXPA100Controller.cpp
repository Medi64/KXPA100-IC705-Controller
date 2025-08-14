#include "KXPA100Controller.h"

//-----------------------------------------------------------------------------
// Statische Member initialisieren
//-----------------------------------------------------------------------------

const char* const KXPA100Controller::_removeChars[] = {
  "^", "B", "N", "R", "T", "V", "M", "P", "F", "S", "W", "D"
};

const int KXPA100Controller::_removeCount =
  sizeof(KXPA100Controller::_removeChars) /
  sizeof(KXPA100Controller::_removeChars[0]);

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
// Konstruktor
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
// Öffentliche Methoden
//-----------------------------------------------------------------------------

void KXPA100Controller::begin() {
  // Serial2 mit inversen RX/TX gesamt initialisieren
  _port.begin(_baud, SERIAL_8N1, _rxPin, _txPin, _inverted);
}

bool KXPA100Controller::checkConnection() {
  String v = txRx("^RV;", false);
  bool ok = v.startsWith("^RV");
  Serial.println(ok ? "Verbunden mit KXPA" : "Keine Verbindung zu KXPA");
  Serial.println(v);
  return ok;
}

String KXPA100Controller::getSWR() {
  float t = txRx("^SW;", true).toFloat() / 10.0f;
  return String(t, 1);
}

String KXPA100Controller::getPower() {
  float t = txRx("^PF;", true).toFloat() / 10.0f;
  if (t > 0) {
    _lastPower = t;
    return String(_lastPower, 0);
  }
  return String(t, 0);
}

String KXPA100Controller::getTemperature() {
  float t = txRx("^TM;", true).toFloat() / 10.0f;
  return String(t, 0);
}

String KXPA100Controller::getAntenna() {
  String a = txRx("^AN;", false);
  a.replace("^", "");
  return a;
}

String KXPA100Controller::getMode() {
  String m = txRx("^MD;", false);
  for (int i = 0; i < 3; ++i) {
    if (m == _modeCmd[i]) return _modeStr[i];
  }
  return m;
}

String KXPA100Controller::getVoltage() {
  float v = txRx("^SV;", true).toFloat() / 1000.0f;
  return String(v, 1);
}

String KXPA100Controller::getFaultCodes() {
  String f = txRx("^FL;", false);
  f.replace("^FL", "");
  return f;
}

int KXPA100Controller::getBand() {
  String b = txRx("^BN;", true);
  return b.toInt();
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
  return -1; // Frequency not found
}

void KXPA100Controller::setBand(int idx) {
  if (idx < 0 || idx >= (int)_bandCount) return;
  _port.write(_bandTable[idx].bandCmd);
  _port.write(_bandTable[idx].antennaCmd);
  }


//-----------------------------------------------------------------------------
// Private TX/RX
//-----------------------------------------------------------------------------

String KXPA100Controller::txRx(const char* cmd, bool strip) {
  _port.write(cmd);
  delay(_delayComm);
  String resp = _port.readStringUntil(';');
  if (strip) {
    for (int i = 0; i < _removeCount; ++i) {
      resp.replace(_removeChars[i], "");
    }
  }
  return resp;
}
