// The BOOT button, joining WiFi and the setup page.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// ---------- factory reset: hold BOOT for 5 s while running ----------
// Not checked at power-on: holding BOOT then puts the chip in download mode.
#if CONFIG_IDF_TARGET_ESP32C3
static const int RESET_PIN = 9;     // C3 BOOT button
#else
static const int RESET_PIN = 0;     // classic ESP32 BOOT button (GPIO9 is a flash pin there)
#endif
static void forgetWiFi() { prefs.begin("wifi", false); prefs.clear(); prefs.end(); }
// Everything an owner chose. The blocklist and the printed setup code stay.
static void eraseSettings() {
  for (const char* path : BACKUP_FILES) LittleFS.remove(path);     // whatever a backup holds is the owner's
  for (const char* path : {"/upstream.cfg", "/update.cfg", "/upstream.cfg.new", "/update.cfg.new"})
    LittleFS.remove(path);
  dropRestore();                                                   // and the half-written copies
}
static void pollResetButton() {
  static uint32_t since = 0;
  if (updateUntil && !updatesAllowed()) updateUntil = 0;   // expired; also survives millis() wrap
  if (digitalRead(RESET_PIN) != LOW) {
    if (since && (int32_t)(millis() - since) >= 50) {      // a short press, debounced
      updateUntil = (millis() + UPDATE_WINDOW_MS) | 1;
      Serial.println("[ota] network firmware updates open for 5 minutes; sign-in brake off for 1");
    }
    since = 0; return;
  }
  if (!since) since = millis() | 1;
  else if (millis() - since >= 5000) {
    forgetWiFi(); clearAdminPassword(); eraseSettings();
    Serial.println("[reset] WiFi, password and settings cleared; release BOOT");
    while (digitalRead(RESET_PIN) == LOW) delay(10);
    ESP.restart();
  }
}

// ---------- WiFi provisioning (captive portal) ----------
// Only credentials entered on the setup page are used; nothing is compiled in.
static bool hasCreds() {
  prefs.begin("wifi", true); const bool stored = prefs.getString("ssid", "").length() > 0; prefs.end();
  return stored;
}
static bool connectWiFi() {
  prefs.begin("wifi", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (!ss.length()) return false;                     // unconfigured
  const char* ssid = ss.c_str();
  const char* pass = pw.c_str();
  Serial.printf("WiFi: connecting to \"%s\"\n", ssid);
  WiFi.mode(WIFI_STA); WiFi.setSleep(false);
  // Mesh networks share one name: look at every channel and join the strongest point,
  // not the first one found. Costs a few seconds at startup.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.begin(ssid, pass);
#if defined(WIFI_TX_POWER)
  WiFi.setTxPower((wifi_power_t)WIFI_TX_POWER);    // e.g. -DWIFI_TX_POWER=WIFI_POWER_8_5dBm
#endif
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 30000) { delay(250); Serial.print("."); }
  Serial.println();
#if CONFIG_IDF_TARGET_ESP32C3 && !defined(WIFI_TX_POWER)
  // Some C3 SuperMini boards have a badly matched antenna and only work at reduced TX
  // power (#50). If full power didn't connect, retry once at 8.5 dBm before giving up.
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi: retrying at 8.5 dBm (C3 SuperMini antenna quirk)");
    WiFi.disconnect(); delay(200); WiFi.begin(ssid, pass); WiFi.setTxPower(WIFI_POWER_8_5dBm);
    t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) { delay(250); Serial.print("."); }
    Serial.println();
  }
#endif
  return WiFi.status() == WL_CONNECTED;
}

#define FIELD "style='width:100%;box-sizing:border-box;padding:11px;margin:6px 0;border-radius:6px;border:1px solid #30363d;background:#161b22;color:#c9d1d9'"
// Password fields: no auto-capitalise or auto-correct once "Show passwords" reveals them.
#define SECRET "type=password class=pw autocapitalize=off autocorrect=off spellcheck=false"
static String portalToken;   // per-boot form token: only a page we served can submit

static void sendPortalPage(int code, const char* error) {
  String html =
    "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>C3 AdBlock setup</title>"
    "<body style='font:16px system-ui,sans-serif;max-width:420px;margin:36px auto;padding:0 16px;background:#0d1117;color:#c9d1d9'>"
    "<h2>&#128737; C3 AdBlock &mdash; setup</h2>";
  if (*error) html += String("<p style='color:#f85149'>") + error + "</p>";   // fixed strings only
  html += "<form method=POST action=/wifisave><input type=hidden name=t value='" + portalToken + "'>"
    "<p style='color:#8b949e'>Your WiFi</p>"
    // A real <select> is usable on every phone; the datalist this used to be
    // renders an affordance in several in-app browsers but no list, so picking
    // a network looked impossible. Typing the name still covers hidden APs.
    "<select name=s " FIELD ">" + portalOpts + "</select>"
    "<input name=s2 maxlength=32 placeholder='or type the WiFi name' " FIELD ">"
    "<input name=p " SECRET " maxlength=63 placeholder='WiFi password' " FIELD ">";
  if (hasAdminPassword())
    html += "<p style='color:#8b949e'>Current admin password, to allow this change</p>"
            "<input name=a " SECRET " maxlength=63 required placeholder='Admin password' " FIELD ">";
  else
    html += "<p style='color:#8b949e'>Create the admin password (user: admin), 8 to 63 characters</p>"
            "<input name=a " SECRET " minlength=8 maxlength=63 required autocomplete=new-password placeholder='New admin password' " FIELD ">"
            "<input name=a2 " SECRET " minlength=8 maxlength=63 required autocomplete=new-password placeholder='Repeat it' " FIELD ">";
  html += "<label style='display:block;margin:8px 0;color:#8b949e'><input type=checkbox "
          "onchange=\"for(const i of document.querySelectorAll('.pw'))i.type=this.checked?'text':'password'\"> Show passwords</label>";
  html += "<button style='width:100%;padding:12px;margin-top:8px;border-radius:6px;border:0;background:#3fb950;color:#000;font-weight:600;cursor:pointer'>Save</button></form></body>";
  web.sendHeader("Cache-Control", "no-store");
  web.send(code, "text/html", html);
}
static void handlePortalRoot() { sendPortalPage(200, ""); }
static void handleWifiSave() {
  if (web.arg("t") != portalToken) { sendPortalPage(403, "Form expired. Try again."); return; }
  String ss = web.arg("s2"); ss.trim();          // typed name wins
  if (!ss.length()) ss = web.arg("s");           // ...otherwise the picked one
  const String pw = web.arg("p"), admin = web.arg("a");
  if (!ss.length() || ss.length() > 32) { sendPortalPage(400, "Enter a WiFi name."); return; }
  if (pw.length() && (pw.length() < SECRET_MIN || pw.length() > SECRET_MAX)) { sendPortalPage(400, "WiFi password must be 8 to 63 characters."); return; }
  if (hasAdminPassword()) {
    const uint32_t ip = (uint32_t)web.client().remoteIP();
    if (lockouts.isLocked(ip, millis())) { sendPortalPage(429, "Too many wrong passwords. Wait 30 seconds."); return; }
    if (!mayTry(ip)) { sendPortalPage(429, "Busy. Try again in a few seconds."); return; }
    if (!samePassword(admin.c_str(), adminPassword())) { lockouts.recordFailure(ip, millis()); sendPortalPage(403, "Wrong admin password."); return; }
    lockouts.recordSuccess(ip);
  } else {
    const PassError e = checkNewPassword(admin.c_str(), web.arg("a2").c_str());
    if (e == PassError::Mismatch) { sendPortalPage(400, "Admin passwords do not match."); return; }
    if (e != PassError::None) { sendPortalPage(400, "Admin password must be 8 to 63 characters."); return; }
    if (!saveAdminPassword(admin)) { sendPortalPage(500, "Could not save the password."); return; }
  }
  prefs.begin("wifi", false); prefs.putString("ssid", ss); prefs.putString("pass", pw); prefs.end();
  web.send(200, "text/html", "<!doctype html><meta charset=utf-8><body style='font:16px system-ui;text-align:center;margin-top:60px'>"
                             "&#9989; Saved. Restarting and joining <b>" + htmlEscape(ss) + "</b>&hellip;<br><br>"
                             "Reconnect your phone to your normal WiFi, then find the box at <b>c3adblock.local</b>.</body>");
  delay(900); ESP.restart();     // the one deliberate delay: let the reply leave before rebooting
}
// Never returns — blocks in the portal loop until creds are saved (then reboots).
static void startConfigPortal() {
  // Bring the radio up before the first scan. An unconfigured device gets here
  // straight from connectWiFi() without any WiFi call, and the first scan right
  // after boot can come back empty - which left the network list with no
  // entries at all. Start the station, then retry a few times.
  WiFi.mode(WIFI_STA);
  delay(200);
  int n = 0;
  for (int attempt = 1; attempt <= 3 && n <= 0; attempt++) {
    if (attempt > 1) delay(700);
    n = WiFi.scanNetworks();
    Serial.printf("[setup] scan %d/3: %d networks\n", attempt, n);
  }
  portalOpts = "<option value=''>-- pick your network --</option>";
  for (int i = 0; i < n && i < 15; i++) {
    const String s = WiFi.SSID(i);
    portalOpts += "<option value='" + htmlEscape(s) + "'>" + htmlEscape(s) + "</option>";
  }
  uint8_t mac[6]; WiFi.macAddress(mac);
  char ap[24]; snprintf(ap, sizeof(ap), "C3-AdBlock-%02X%02X", mac[4], mac[5]);
  const char* code = setupCode();                // radio is on: hardware RNG is valid
  portalToken = String((uint32_t)
                       esp_random()
                       , HEX);
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(ap, code)) {                  // WPA2; never fall back to an open hotspot
    Serial.println("[setup] hotspot failed; restarting"); delay(3000); ESP.restart();
  }
  WiFi.setTxPower(WIFI_POWER_8_5dBm);          // the phone is right next to it; also avoids the
  IPAddress apIP = WiFi.softAPIP();
  dnsPortal.start(53, "*", apIP);              // catch-all -> phones pop the captive portal
  web.on("/", handlePortalRoot);
  web.on("/wifisave", HTTP_POST, handleWifiSave);
  web.onNotFound(handlePortalRoot);            // any captive-portal probe -> the form
  web.begin();
  Serial.printf("\n[setup] Join WiFi \"%s\" with setup code %s (page: http://%s)\n",
                ap, code, apIP.toString().c_str());
  // A configured device that merely failed to join (router rebooting, weak signal) must not
  // get stuck here: if nobody is using the portal, reboot and retry WiFi every 3 minutes.
  const bool configured = hasCreds();
  uint32_t t0 = millis();
  while (true) {
    dnsPortal.processNextRequest(); web.handleClient(); pollResetButton(); delay(2);
    if (WiFi.softAPgetStationNum() > 0) t0 = millis();          // someone is setting it up
    if (configured && millis() - t0 > 180000UL) { Serial.println("[setup] retrying WiFi"); ESP.restart(); }
  }
}
