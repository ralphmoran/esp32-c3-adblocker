// Which address does what.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

static void registerRoutes() {
  { const char* hdrs[] = { CSRF_HEADER }; web.collectHeaders(hdrs, 1); }
  web.on("/", []() {
    if (!requireLogin()) return;
    web.sendHeader("Content-Encoding", "gzip");
    web.sendHeader("X-Frame-Options", "DENY");     // no other page may frame the controls
    web.send_P(200, "text/html", (PGM_P)PAGE_GZ, sizeof(PAGE_GZ));
  });
  web.on("/stats.json", handleStats);
  web.on("/queries.json", handleQueries);
  web.on("/history.json", handleHistory);
  web.on("/activity.json", handleActivity);
  web.on("/ban", handleBan);
  web.on("/clear", handleClear);
  web.on("/bonus", handleBonus);
  web.on("/known", handleKnown);
  web.on("/listed", handleListed);
  web.on("/backup", handleBackup);
  web.on("/restore", HTTP_POST, handleRestoreDone, handleRestoreUpload);   // auth inside, like /upload
  web.on("/group", handleGroup);
  web.on("/filter", handleFilter);
  web.on("/assign", handleAssign);
  web.on("/rule", handleRule);
  web.on("/timezone", handleTimeZone);
  web.on("/time", handleBrowserTime);
  // The newest choice wins: blocking a domain drops its allow entry, and vice versa.
  web.on("/addblock", []() { if (!requireAuth()) return; removeDomain(allowed, web.arg("d")); replyDone(addDomain(custom, web.arg("d"))); });
  web.on("/unblock",  []() { if (!requireAuth()) return; replyDone(removeDomain(custom, web.arg("d"))); });
  web.on("/allow",    []() { if (!requireAuth()) return; removeDomain(custom, web.arg("d")); replyDone(addDomain(allowed, web.arg("d"))); });
  web.on("/unallow",  []() { if (!requireAuth()) return; replyDone(removeDomain(allowed, web.arg("d"))); });
  web.on("/name",     []() { if (!requireAuth()) return; uint8_t mac[6]; replyDone(parseMac(web.arg("mac").c_str(), mac) && setName(mac, web.arg("n"))); });
  web.on("/pause", []() {                    // /pause?s=300  (0 or absent = indefinite)
    if (!requireAuth()) return;
    long s = web.hasArg("s") ? web.arg("s").toInt() : 0;
    blockingOn = false; resumeAt = (s > 0) ? millis() + (uint32_t)s * 1000UL : 0;
    web.send(200, "text/plain", "paused");
  });
  web.on("/resume", []() { if (!requireAuth()) return; blockingOn = true; resumeAt = 0; web.send(200, "text/plain", "resumed"); });
  web.on("/forgetwifi", []() { if (!requireAuth()) return; web.send(200, "text/plain", "cleared — rebooting into setup portal");
    forgetWiFi(); delay(500); ESP.restart(); });
  web.on("/upload", HTTP_POST, handleUploadDone, handleUpload);      // blocklist OTA (auth inside handleUpload)
  web.on("/update", HTTP_POST, handleFwUpdateDone, handleFwUpload);  // firmware OTA (auth inside handleFwUpload)
  web.on("/fetchnow", []() { if (!requireAuth()) return; fetchBlocklist(updateUrl); web.send(200, "text/plain", updateStatus); });
  web.on("/setupdate", []() {
    if (!requireAuth()) return;
    if (web.hasArg("u")) {
      const String u = web.arg("u");
      if (u.length() && !u.startsWith("https://")) { web.send(400, "text/plain", "update URL must be https://"); return; }
      updateUrl = u;
    }
    if (web.hasArg("h")) updateIntervalH = constrain(web.arg("h").toInt(), 1L, UPDATE_HOURS_MAX);
    saveUpdateCfg(); web.send(200, "text/plain", "ok");
  });
  web.on("/setdns", []() {               // /setdns?ip=x.x.x.x | ?router=1 | ?reset=1 (built-in)
    if (!requireAuth()) return;
    if (web.hasArg("reset")) upstreamMode = UP_BUILTIN;
    else if (web.hasArg("router")) upstreamMode = UP_ROUTER;
    else {
      IPAddress v;
      if (!v.fromString(web.arg("ip"))) { web.send(400, "text/plain", "not an IPv4 address"); return; }
      if (!usableResolver(v)) { web.send(400, "text/plain", "0.0.0.0 / broadcast is not a resolver"); return; }
      if (v == WiFi.localIP()) { web.send(400, "text/plain", "that is this device; pick another resolver"); return; }
      upstreamSaved = v; upstreamMode = UP_CUSTOM;
    }
    upstreamSave(); upstreamApply();
    Serial.printf("[dns] upstream -> %s (%s)\n", upstreamDns.toString().c_str(), upstreamSource);
    web.send(200, "text/plain", upstreamDns.toString());
  });
}
