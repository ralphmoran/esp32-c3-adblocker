// Escaping, and who may sign in.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// ---------- web ----------
static String jesc(const String& s) { String o; for (char ch : s) { if (ch == '"' || ch == '\\') o += '\\'; o += ch; } return o; }
// HTML text/attribute escaping for the setup portal. jesc() covers JSON (stats
// endpoint); the portal builds HTML, and its inputs — a scanned SSID, the
// submitted WiFi name — are attacker-controllable during provisioning (the
// portal AP is open, and a nearby attacker can also broadcast an SSID of their
// choosing). Without escaping both, a crafted SSID/name is reflected script
// into the setup page, the same class as the dashboard XSS fixed earlier.
static String htmlEscape(const String& s) {
  String o; o.reserve(s.length());
  for (char ch : s) {
    switch (ch) {
      case '&':  o += "&amp;";  break;
      case '<':  o += "&lt;";   break;
      case '>':  o += "&gt;";   break;
      case '"':  o += "&quot;"; break;
      case '\'': o += "&#39;";  break;
      default:   o += ch;
    }
  }
  return o;
}

#include "page_gz.h"   // dashboard, compressed from web/ at build time

// ---------- login ----------
static const char* ADMIN_USER = "admin";
static LockoutTable lockouts;
// A short BOOT press proves someone is at the board: it opens network updates and, for the
// first minute only, lifts the brake that strangers' wrong guesses put on new sign-ins.
static const uint32_t UPDATE_WINDOW_MS = 300000;
static uint32_t updateUntil = 0;                        // 0 = closed
static bool updatesAllowed() { return updateUntil && (int32_t)(updateUntil - millis()) > 0; }
static const uint32_t SIGNIN_WINDOW_MS = 60000;   // short: guessing is unbraked meanwhile
static bool mayTry(uint32_t ip) {
  const bool justPressed = updatesAllowed() && updateUntil - millis() > UPDATE_WINDOW_MS - SIGNIN_WINDOW_MS;
  return justPressed || lockouts.takeTurn(ip, millis());
}
static const uint32_t OTA_CLIENT = 1;   // lockout key for OTA (never a real client address)
enum class Login { Ok, NoPassword, Locked, Denied };

static Login checkLogin() {
  if (!hasAdminPassword()) return Login::NoPassword;      // nothing stored = nothing allowed
  const uint32_t ip = (uint32_t)web.client().remoteIP();
  if (lockouts.isLocked(ip, millis())) return Login::Locked;
  if (!web.hasHeader("Authorization")) return Login::Denied;   // a browser's first try: not a failure
  if (!mayTry(ip)) return Login::Locked;                       // only real attempts use a turn
  if (isBasicAuth(web.header("Authorization").c_str()) && web.authenticate(ADMIN_USER, adminPassword())) { lockouts.recordSuccess(ip); return Login::Ok; }
  lockouts.recordFailure(ip, millis());
  return Login::Denied;
}
static void refuseLogin(Login why) {
  if (why == Login::NoPassword) web.send(403, "text/plain", "Locked: no admin password. Hold BOOT for 5 seconds, then run setup.");
  else if (why == Login::Locked) web.send(429, "text/plain", "Too many wrong passwords. Wait 30 seconds.");
  else web.requestAuthentication();
}
static bool requireLogin() {
  const Login result = checkLogin();
  if (result != Login::Ok) refuseLogin(result);
  return result == Login::Ok;
}
