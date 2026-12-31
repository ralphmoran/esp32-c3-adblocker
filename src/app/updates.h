// Replacing the blocklist and the firmware.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// ---------- blocklist swap (shared by upload + remote fetch) ----------
// A new list is written to /blocklist.new and replaces the live one only after it checks
// out. The live list is never removed first: with no room for both, the update is refused
// and the list has to be loaded over USB (pio run -t uploadfs).
static size_t fsFree() {
  return LittleFS.totalBytes() - LittleFS.usedBytes();
}
static bool beginBlocklistSwap(size_t expected, String& why) {   // expected = 0 if unknown
  LittleFS.remove("/blocklist.new");
  if (!expected && blocklist) expected = blocklist.size();   // unknown: assume similar size
  if (fsFree() > expected + 16384) return true;              // 16 KB littlefs slack
  why = "no room to keep the current list during the update; load it over USB";
  return false;
}
// Valid = non-empty, whole 5-byte entries, complete (if the size was announced), and
// strictly ascending. The ordering check rejects HTML error pages, other forks' formats
// and corrupted files, which the old "size % 5 == 0" test let through.
static bool validBlocklistFile(const char* path, size_t expectSize, String& why) {
  File f = LittleFS.open(path, "r");
  if (!f) { why = "missing"; return false; }
  size_t sz = f.size();
  if (!sz || sz % HASH_BYTES) { f.close(); why = "size " + String((unsigned)sz) + " not a multiple of 5"; return false; }
  if (expectSize && sz != expectSize) { f.close(); why = "truncated (" + String((unsigned)sz) + "/" + String((unsigned)expectSize) + " B)"; return false; }
  uint8_t b[HASH_BYTES * 100]; uint64_t prev = 0; bool first = true; size_t idx = 0;
  while (f.available()) {
    int n = f.read(b, sizeof(b)); if (n <= 0) break;
    for (int k = 0; k + HASH_BYTES <= n; k += HASH_BYTES, idx++) {
      uint64_t v = unpackHash(b + k);
      if (!first && v <= prev) { f.close(); why = "not a sorted blocklist (entry " + String((unsigned)idx) + ")"; return false; }
      prev = v; first = false;
    }
  }
  f.close(); return true;
}
// expectSize is what was received, so a short or failed write cannot go live.
static bool commitNewBlocklist(size_t expectSize, String& why) {
  if (!validBlocklistFile("/blocklist.new", expectSize, why)) {
    LittleFS.remove("/blocklist.new");
    Serial.printf("[swap] rejected: %s\n", why.c_str());
    return false;
  }
  retireBlocklist();
  const bool renamed = LittleFS.rename("/blocklist.new", BLOCKLIST_PATH);   // atomic replace
  if (!renamed) why = "rename failed";
  reopenBlocklist();
  return renamed;
}

// ---------- login for file uploads ----------
// The login is checked when a file starts arriving and acted on when the request ends.
struct UploadAuth {
  Login login = Login::Denied;
  bool granted = false;
  bool start(bool permitted) {
    login = web.header(CSRF_HEADER) == CSRF_VALUE ? checkLogin() : Login::Denied;
    return granted = login == Login::Ok && permitted;
  }
  void drop() { granted = false; }      // aborted: no reuse by a later request
  // In the final handler. `blocked` answers a signed-in request that was not permitted.
  bool finish(const char* blocked = "") {
    const Login was = login;
    login = Login::Denied;
    if (!granted) {
      if (was == Login::Ok) web.send(403, "text/plain", blocked);
      else refuseLogin(was);
      return false;
    }
    granted = false;                     // one authorisation per upload
    return requireAuth();                // the flag may be left from a broken request
  }
};

// ---------- OTA blocklist update (browser upload) ----------
static bool upOk = false;
static String upWhy;
static UploadAuth listAuth;
static File upFile;
static void handleUploadDone() {
  if (!listAuth.finish()) return;
  web.send(upOk ? 200 : 500, "text/plain", upOk ? String("ok") : "rejected: " + upWhy);
}
static void handleUpload() {
  HTTPUpload& u = web.upload();
  switch (u.status) {
    case UPLOAD_FILE_START:
      if (!listAuth.start(true)) { Serial.println("[ota] blocklist upload: auth/CSRF check failed"); break; }
      upOk = false; upWhy = "";
      if (!beginBlocklistSwap(web.clientContentLength(), upWhy)) break;
      upFile = LittleFS.open("/blocklist.new", "w");
      if (!upFile) upWhy = "fs open failed";
      Serial.printf("[ota] receiving %s\n", u.filename.c_str());
      break;
    case UPLOAD_FILE_WRITE:
      if (listAuth.granted && upFile) upFile.write(u.buf, u.currentSize);
      break;
    case UPLOAD_FILE_END:
      if (!listAuth.granted || !upFile) break;                 // upWhy already says why
      upFile.close();
      upOk = commitNewBlocklist(u.totalSize, upWhy);
      Serial.printf("[ota] %s -> %u domains\n", upOk ? "OK" : "REJECTED", numHashes);
      break;
    case UPLOAD_FILE_ABORTED:
      if (!listAuth.granted) break;
      if (upFile) upFile.close();
      LittleFS.remove("/blocklist.new");
      listAuth.drop();
      Serial.println("[ota] aborted");
      break;
  }
}

// ---------- remote blocklist auto-update ----------
static const long UPDATE_HOURS_MAX = 720;      // a month; far inside what millis() can count
static void loadUpdateCfg() {
  File f = LittleFS.open("/update.cfg", "r"); if (!f) return;
  updateUrl = f.readStringUntil('\n'); updateUrl.trim();
  String iv = f.readStringUntil('\n'); iv.trim(); if (iv.length()) updateIntervalH = constrain(iv.toInt(), 1L, UPDATE_HOURS_MAX);
  f.close();
}
static void saveUpdateCfg() {
  replaceFile("/update.cfg", [](File& f) {
    return f.println(updateUrl) >= updateUrl.length() && f.println(updateIntervalH) > 0;
  });
}
#include "update_roots.h"
static bool fetchBlocklist(String url) {
  url.trim(); if (!url.length()) { updateStatus = "no url set"; return false; }
  if (!url.startsWith("https://")) { updateStatus = "url must be https"; return false; }   // also covers old saved URLs
  Serial.printf("[remote] GET %s\n", url.c_str());
  WiFiClientSecure cs;
  cs.setCACert(UPDATE_ROOTS);      // reject forged servers
  HTTPClient http; http.setTimeout(20000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);  // GitHub release -> CDN redirect
  if (!http.begin(cs, url)) { updateStatus = "begin failed"; return false; }
  int code = http.GET();
  if (code != HTTP_CODE_OK) { http.end(); updateStatus = "HTTP " + String(code); Serial.printf("[remote] %s\n", updateStatus.c_str()); return false; }
  const int len = http.getSize();
  String why;
  if (len <= 0) why = "server sent no length";          // a cut-off list would look complete
  else beginBlocklistSwap(len, why);
  File f;
  if (!why.length() && !(f = LittleFS.open("/blocklist.new", "w"))) why = "fs open failed";
  if (why.length()) { http.end(); updateStatus = "rejected: " + why; Serial.printf("[remote] %s\n", updateStatus.c_str()); return false; }
  WiFiClient* stream = http.getStreamPtr(); uint8_t b[1024]; size_t total = 0; uint32_t idle = millis();
  const uint32_t started = idle;                          // a trickling server must end too
  while (http.connected() && (int)total < len && millis() - started < 300000UL) {
    size_t avail = stream->available();
    if (avail) { int n = stream->readBytes(b, avail > sizeof(b) ? sizeof(b) : avail); if (n > 0) { f.write(b, n); total += n; idle = millis(); } }
    else { if (millis() - idle > 15000) break; delay(2); }
  }
  f.close(); http.end();
  bool ok = commitNewBlocklist(len, why);
  updateStatus = ok ? ("ok: " + String(numHashes) + " domains") : ("rejected: " + why);
  Serial.printf("[remote] %s\n", updateStatus.c_str());
  return ok;
}

// ---------- network firmware updates: only after someone presses BOOT ----------
// A stolen password alone must not be enough to replace the firmware.

// ---------- firmware OTA (browser upload of firmware.bin -> reboot) ----------
static UploadAuth firmwareAuth;
static void handleFwUpdateDone() {
  if (!firmwareAuth.finish("Tap the BOOT button on the board once (do not hold), then click Flash firmware again within 5 minutes.")) return;
  bool ok = !Update.hasError();
  web.send(ok ? 200 : 500, "text/plain", ok ? "ok, rebooting" : "firmware update failed");
  if (ok) { delay(300); ESP.restart(); }
}
static void handleFwUpload() {
  HTTPUpload& u = web.upload();
  if (u.status == UPLOAD_FILE_START) {
    if (!firmwareAuth.start(updatesAllowed())) { Serial.println("[fw-ota] rejected: login, CSRF or BOOT not pressed"); return; }
    Serial.printf("[fw-ota] %s\n", u.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (!firmwareAuth.granted) return;
    if (Update.write(u.buf, u.currentSize) != u.currentSize) Update.printError(Serial);
  } else if (u.status == UPLOAD_FILE_END) {
    if (!firmwareAuth.granted) return;
    if (Update.end(true)) Serial.printf("[fw-ota] %u bytes OK\n", u.totalSize);
    else Update.printError(Serial);
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    if (!firmwareAuth.granted) return;
    Update.abort();
    firmwareAuth.drop();
    Serial.println("[fw-ota] aborted");
  }
}
