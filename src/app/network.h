// The clock, the device table and the upstream resolver.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// ---------- clock ----------
// Schedules need the time of day. The router is asked first, then public servers;
// a signed-in browser fills in if none answers. The chosen zone localises it.
static Clock clockNow() {                      // call with the state lock held
  static Clock c = {};
  const time_t t = time(nullptr);
  const bool set = t > 1700000000, local = timeZone.length() > 0;
  if ((uint32_t)t != c.epoch || local != c.local) {             // at most once a second
    struct tm tm; localtime_r(&t, &tm);
    c = Clock{set, local, (uint32_t)t, (uint8_t)tm.tm_wday, (uint16_t)(tm.tm_hour * 60 + tm.tm_min)};
  }
  return c;
}
static void applyZone() {
  setenv("TZ", timeZone.length() ? timeZone.c_str() : "UTC0", 1); tzset();
}
static void startClock() {
  File f = LittleFS.open("/tz.txt", "r");
  if (f) { String z = f.readStringUntil('\n'); z.trim(); if (validZone(z.c_str())) timeZone = z; f.close(); }
  static char router[16];                      // SNTP keeps the pointer
  strlcpy(router, WiFi.gatewayIP().toString().c_str(), sizeof(router));
  configTzTime(timeZone.length() ? timeZone.c_str() : "UTC0", router, "pool.ntp.org", "time.google.com");
  applyZone();
}

// ---------- client table ----------
// The address table belongs to the network stack, so it is read from inside its context.
struct MacQuery { ip4_addr_t ip; uint8_t mac[6]; bool ask; };   // ask: if unknown, send an ARP request
static esp_err_t findMac(void* context) {
  MacQuery& q = *static_cast<MacQuery*>(context);
  struct eth_addr* eth = nullptr; const ip4_addr_t* found = nullptr;
  for (struct netif* nif = netif_list; nif; nif = nif->next)
    if (etharp_find_addr(nif, &q.ip, &eth, &found) >= 0 && eth) { memcpy(q.mac, eth->addr, 6); return ESP_OK; }
  if (q.ask && netif_default) etharp_request(netif_default, &q.ip);
  return ESP_OK;
}
static void getMac(uint32_t ip, uint8_t* mac, bool ask = false) {
  MacQuery q = {};
  q.ip.addr = ip;
  q.ask = ask;
  esp_netif_tcpip_exec(findMac, &q);
  memcpy(mac, q.mac, 6);
}
// One device, one row: a device that changed address takes its history with it.
static Dev* mergeByMac(int keep) {
  if (!macKnown(clients[keep].mac)) return &clients[keep];
  for (int i = 0; i < numClients; i++) {
    if (i == keep || memcmp(clients[i].mac, clients[keep].mac, 6)) continue;
    Dev& c = clients[keep];
    c.blocked += clients[i].blocked;
    c.allowed += clients[i].allowed;
    c.activity.add(clients[i].activity);
    queries.move(clients[i].ip, c.ip);
    recentBlocked.move(clients[i].ip, c.ip);
    clients[i] = clients[--numClients];
    if (keep == numClients) keep = i;
    break;
  }
  return &clients[keep];
}
static Dev* getClient(uint32_t ip) {          // never fails: a full table forgets the quietest
  const uint32_t now = millis();
  int slot = 0;
  for (int i = 0; i < numClients; i++) {
    if (clients[i].ip == ip) {
      clients[i].lastSeen = now;
      uint8_t mac[6]; getMac(ip, mac);       // it may arrive late, or the address change hands
      if (!macKnown(mac) || !memcmp(mac, clients[i].mac, 6)) return &clients[i];
      if (macKnown(clients[i].mac)) {        // the address now belongs to another device
        clients[i].blocked = clients[i].allowed = 0;
        clients[i].activity = {};
      }
      memcpy(clients[i].mac, mac, 6);
      return mergeByMac(i);
    }
    if (now - clients[i].lastSeen > now - clients[slot].lastSeen) slot = i;
  }
  if (numClients < MAX_CLIENTS) slot = numClients++;
  Dev* c = &clients[slot];
  c->ip = ip; c->blocked = c->allowed = 0; c->lastSeen = now; c->activity = {};
  getMac(ip, c->mac);
  return mergeByMac(slot);
}
// A row made while its device could not be identified (off, or not yet heard from) is
// looked up again for the dashboard. A device that is on answers in time for the next refresh.
static void learnMacs() {
  for (int i = 0;; i++) {
    uint32_t ip;
    {
      StateGuard g;
      if (i >= numClients) return;
      if (macKnown(clients[i].mac)) continue;
      ip = clients[i].ip;
    }
    uint8_t mac[6]; getMac(ip, mac, true);
    if (!macKnown(mac)) continue;
    StateGuard g;
    if (i < numClients && clients[i].ip == ip) { memcpy(clients[i].mac, mac, 6); mergeByMac(i); }
  }
}

// ---------- upstream resolver ----------
// Allowed lookups are forwarded to one of:
//   built-in (default) - the compile-time UPSTREAM_IP (Quad9). Independent of the LAN, which
//                        matters because this box is often the BACKUP for a Pi-hole/AdGuard
//                        that the router hands out over DHCP; forwarding there would fail
//                        exactly when the backup is needed.
//   router             - the DNS the router hands out over DHCP (else the gateway), opt-in.
//   custom             - an address set on the dashboard.
// Persisted in /upstream.cfg ("router" or an IPv4 address; absent = built-in).
enum UpstreamMode { UP_BUILTIN, UP_ROUTER, UP_CUSTOM };
static UpstreamMode upstreamMode = UP_BUILTIN;
static IPAddress    upstreamSaved;               // the custom address, when UP_CUSTOM
static const char*  upstreamSource = "built-in";
// 0.0.0.0 and 255.255.255.255 parse as valid IPv4 but would silently stop all forwarding.
static bool usableResolver(const IPAddress& ip) { return (uint32_t)ip != 0 && (uint32_t)ip != 0xFFFFFFFF; }
static void upstreamApply() {
  StateGuard g;
  const IPAddress self = WiFi.localIP();
  if (upstreamMode == UP_CUSTOM) { upstreamDns = upstreamSaved; upstreamSource = "custom"; return; }
  if (upstreamMode == UP_ROUTER) {
    const IPAddress dhcp = WiFi.dnsIP(), gw = WiFi.gatewayIP();
    if ((uint32_t)dhcp != 0 && dhcp != self) { upstreamDns = dhcp; upstreamSource = "router (dhcp)"; return; }
    if ((uint32_t)gw != 0 && gw != self)     { upstreamDns = gw;   upstreamSource = "router (gateway)"; return; }
  }
  upstreamDns = UPSTREAM; upstreamSource = "built-in";
}
static void upstreamLoad() {
  upstreamMode = UP_BUILTIN;
  File f = LittleFS.open("/upstream.cfg", "r");
  if (f) {
    String l = f.readStringUntil('\n'); l.trim(); f.close();
    IPAddress ip;
    if (l == "router") upstreamMode = UP_ROUTER;
    else if (l.length() && ip.fromString(l) && usableResolver(ip)) { upstreamSaved = ip; upstreamMode = UP_CUSTOM; }
  }
  upstreamApply();
}
static void upstreamSave() {
  if (upstreamMode == UP_BUILTIN) { LittleFS.remove("/upstream.cfg"); return; }
  const String value = upstreamMode == UP_ROUTER ? String("router") : upstreamSaved.toString();
  replaceFile("/upstream.cfg", [&](File& f) { return f.println(value) >= value.length(); });
}
