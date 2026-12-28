// Stored credentials: the admin password (dashboard + OTA) and the setup code
// (WPA2 key of the setup hotspot). Both live in NVS namespace "auth" and are read
// once, then served from RAM. Nothing here is compiled into the firmware.
#pragma once
#include <Arduino.h>
#if defined(ESP8266)
  #include "prefs_shim.h"
#else
  #include <Preferences.h>
#endif
#include "auth_rules.h"

static String authPass, authCode;

static void loadAuth() {
  Preferences p;
  p.begin("auth", true);
  authPass = p.getString("admin", "");
  authCode = p.getString("code", "");
  p.end();
}
static bool hasAdminPassword() { return authPass.length() >= SECRET_MIN; }
static const char* adminPassword() { return authPass.c_str(); }

static bool saveAdminPassword(const String& pass) {
  Preferences p;
  if (!p.begin("auth", false)) return false;
  p.putString("admin", pass);
  const bool ok = p.getString("admin", "") == pass;   // read back: never report a lost password as saved
  p.end();
  if (ok) authPass = pass;
  return ok;
}

// Created on first use and kept across factory resets, so a printed label stays valid.
// Call only with the radio on: that is what makes the hardware RNG truly random.
static const char* setupCode() {
  if (authCode.length() != SETUP_CODE_LEN) {
    uint8_t rnd[SETUP_CODE_LEN];
    for (size_t i = 0; i < SETUP_CODE_LEN; i++) {
#if defined(ESP8266)
      rnd[i] = (uint8_t)ESP.random();
#else
      rnd[i] = (uint8_t)esp_random();
#endif
    }
    char code[SETUP_CODE_LEN + 1];
    makeSetupCode(rnd, code);
    authCode = code;
    Preferences p;
    p.begin("auth", false); p.putString("code", authCode); p.end();
  }
  return authCode.c_str();
}

// Factory reset of the password; the setup code stays.
static void clearAdminPassword() {
  Preferences p;
  p.begin("auth", false); p.putString("admin", ""); p.end();
  authPass = "";
}
