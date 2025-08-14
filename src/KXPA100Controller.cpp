#include "KXPA100Controller.h"

//-----------------------------------------------------------------------------
// Statische Member initialisieren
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
  String v = txRx("^RV;");
  bool ok = v.startsWith("^RV");
  Serial.println(ok ? "Verbunden mit KXPA" : "Keine Verbindung zu KXPA");
  Serial.println(v);
  return ok;
}

String KXPA100Controller::getSWR() {
  String s = txRx("^SW;");
  s.replace("^SW", "");
  s.replace(";", "");
  float swr = s.toFloat() / 10.0f;
  return String(swr, 1);
}

String KXPA100Controller::getPower() {
  String p = txRx("^PF;");
  p.replace("^PF", "");
  p.replace(";","");
  float pp = p.toFloat() / 10.0f;
  return String(pp, 0);
}

String KXPA100Controller::getTemperature() {
  String t = txRx("^TM;");
  t.replace("^TM", "");
  t.replace(";", "");
  float tt = t.toFloat() / 10.0f;
  return String (tt, 0);
}

String KXPA100Controller::getAntenna() {
  String a = txRx("^AN;");
  return a;
}

String KXPA100Controller::getMode() {
  String m = txRx("^MD;");
  for (int i = 0; i < 3; ++i) {
    if (m == _modeCmd[i]) return _modeStr[i];
  }
  return m;
}

String KXPA100Controller::getVoltage() {
  String v = txRx("^SV;");
  v.replace("^SV","");
  v.replace(";","");
  float vv = v.toFloat() / 10.0f;
  return String (vv, 1);
}

String KXPA100Controller::getFaultCodes() {
  String f = txRx("^FL;");
  f.replace("^FL", "");
  f.replace(";", "");
  return f;
}

int KXPA100Controller::getBand() {
  String b = txRx("^BN;");
  b.replace("^BN", "");
  b.replace(";", "");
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
  delay(_delayComm * 5); // Wait longer before sending antenna change => does not work otherwise
  _port.write(_bandTable[idx].antennaCmd);
  }


//-----------------------------------------------------------------------------
// Private TX/RX
//-----------------------------------------------------------------------------

String KXPA100Controller::txRx(const char* cmd) {
  _port.write(cmd);
  delay(_delayComm);
  String resp = _port.readStringUntil(';');
  return resp;
}
