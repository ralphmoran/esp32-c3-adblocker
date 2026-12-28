// EEPROM-backed stand-in for the ESP32 NVS "Preferences" API (ESP8266 port).
// Implements only the calls this project uses: begin/end/clear/getString/putString.
// Fixed layout, one magic byte per namespace so each can be written and cleared alone:
//   wifi: magic @0,  ssid 1..33, pass 34..98      (unchanged from earlier firmware)
//   auth: magic @99, admin 100..163, code 164..176
#pragma once
#include <Arduino.h>
#include <EEPROM.h>

class Preferences {
public:
  bool begin(const char* ns, bool readOnly = false) {
    _auth = strcmp(ns, "auth") == 0;
    _readOnly = readOnly;
    EEPROM.begin(SIZE);
    return true;
  }

  void end() { EEPROM.end(); }

  void clear() {
    if (_readOnly) return;
    if (_auth) { putString("admin", ""); putString("code", ""); }
    else       { putString("ssid", "");  putString("pass", ""); }
  }

  String getString(const char* key, const char* def = "") {
    int addr; size_t n;
    if (!field(key, addr, n) || EEPROM.read(magicAt()) != magic()) return String(def);
    char tmp[65];
    size_t i = 0;
    for (; i < n - 1; i++) { tmp[i] = (char)EEPROM.read(addr + i); if (!tmp[i]) break; }
    tmp[i] = 0;
    return String(tmp);
  }

  void putString(const char* key, const String& value) {
    int addr; size_t n;
    if (_readOnly || !field(key, addr, n)) return;
    if (EEPROM.read(magicAt()) != magic()) {           // first write: blank this namespace
      for (int i = _auth ? 100 : 1; i < (_auth ? SIZE : 99); i++) EEPROM.write(i, 0);
      EEPROM.write(magicAt(), magic());
    }
    for (size_t i = 0; i < n - 1; i++) EEPROM.write(addr + i, i < value.length() ? (uint8_t)value[i] : 0);
    EEPROM.write(addr + n - 1, 0);
    EEPROM.commit();
  }

private:
  static const int SIZE = 192;
  bool _readOnly = false, _auth = false;

  int magicAt() const { return _auth ? 99 : 0; }
  uint8_t magic() const { return _auth ? 0xA6 : 0xA5; }
  bool field(const char* key, int& addr, size_t& n) const {
    const String k(key);
    if (!_auth && k == "ssid")  { addr = 1;   n = 33; return true; }
    if (!_auth && k == "pass")  { addr = 34;  n = 65; return true; }
    if (_auth && k == "admin")  { addr = 100; n = 64; return true; }
    if (_auth && k == "code")   { addr = 164; n = 13; return true; }
    return false;
  }
};
