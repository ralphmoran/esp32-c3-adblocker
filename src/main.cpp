// C3 AdBlock — DNS sinkhole + web dashboard for the ESP32-C3 (no PSRAM).
// Blocklist = sorted 40-bit FNV-1a hashes in flash, binary-searched.
// Dashboard at http://c3adblock.local : per-client stats, system info,
// ban clients, add custom block domains. All control state persisted to flash.

#include <Arduino.h>
#include <WiFiUdp.h>
#include <LittleFS.h>
#include <WiFiClientSecure.h>  // https fetch
#include <ArduinoOTA.h>        // network firmware flashing (pio run over wifi)
#include <DNSServer.h>         // captive-portal catch-all DNS
#if defined(ESP8266)
  #include <ESP8266WiFi.h>         // the ESP8266 core has no WiFi.h
  #include <ESP8266WebServer.h>    // the ESP8266 core has no WebServer.h
  #include <ESP8266HTTPClient.h>   // the ESP8266 core has no HTTPClient.h
  #include <ESP8266mDNS.h>
  #include <Updater.h>             // firmware OTA (the ESP8266 core ships Updater.h, not Update.h)
  #include "prefs_shim.h"          // EEPROM-backed stand-in for the NVS "Preferences" API
  typedef ESP8266WebServer WebServer;   // the ESP8266 class carries a different name
  #define UPDATE_SIZE_UNKNOWN ((size_t)0xFFFFFFFF)   // the ESP8266 Updater.h doesn't define it
#else
  #include <WiFi.h>
  #include <WebServer.h>
  #include <HTTPClient.h>        // remote blocklist fetch
  #include <ESPmDNS.h>
  #include <Update.h>           // firmware OTA
  #include <Preferences.h>      // NVS store for provisioned WiFi creds
  #include "lwip/etharp.h"
  #include "lwip/sockets.h"
  #include "esp_task.h"          // ESP_TASK_TCPIP_PRIO
  #include "freertos/message_buffer.h"
  #include "lwip/netif.h"
#endif
#include "auth.h"              // stored admin password + setup code (nothing compiled in)
#include "domain_rules.h"      // domain/name validation + recent-blocked ring
#include "dns_rules.h"         // queries waiting for the upstream reply
#include <sys/time.h>
#include "history.h"           // graph samples
#include "safe_search.h"       // restricted search and YouTube addresses
#include "group_rules.h"       // device groups and per-device blocks

// ---- config ----
#ifndef UPSTREAM_IP
#define UPSTREAM_IP 9, 9, 9, 9                    // Quad9
#endif
#ifndef UPSTREAM_PORT
#define UPSTREAM_PORT 53
#endif
static const IPAddress UPSTREAM(UPSTREAM_IP);   // compile-time fallback
static IPAddress upstreamDns;          // runtime upstream, see upstreamApply()
static const uint16_t DNS_PORT = 53;
static const char* BLOCKLIST_PATH = "/blocklist.bin";
static const int HASH_BYTES = 5;
static const uint64_t HASH_MASK = (1ULL << (HASH_BYTES * 8)) - 1;
// Overridable from build_flags (see platformio.ini): the ESP8266 gets a 1 MB app slot
// and ~80 KB of RAM, so it runs with a smaller index, cache and client/custom tables.
#ifndef INDEX_ENTRIES
#define INDEX_ENTRIES 2048   // 10 KB first-level flash index; ~125 hashes per bucket at 250k
#endif
#ifndef CACHE_SIZE
#define CACHE_SIZE 256       // must be power of 2
#endif
// MAX_RANGE must stay >= ceil(numHashes / INDEX_ENTRIES): inFlash() clamps the bucket
// it scans to MAX_RANGE hashes, so a smaller MAX_RANGE silently misses hashes that
// land in an overfull bucket. The default 112,556-domain list over INDEX_ENTRIES
// buckets is ~110 hashes/bucket, so MAX_RANGE=256 has headroom.
#ifndef MAX_RANGE
#define MAX_RANGE 256        // max hashes per index bucket (fine up to ~1M hashes; flash holds far fewer)
#endif

// ---- globals ----
#if defined(ESP8266)
WiFiUDP dnsServer, upstreamCli;
#endif
WebServer web(80);
File blocklist;
uint32_t numHashes = 0, totalBlocked = 0, totalAllowed = 0;
uint8_t buf[1536];   // fits any non-fragmented UDP reply (EDNS answers can exceed 512)

// first-level flash index (sorted sample hashes) + small direct-mapped cache
static uint8_t blIndex[INDEX_ENTRIES][HASH_BYTES];
static uint8_t cacheKey[CACHE_SIZE][HASH_BYTES];
static uint8_t cacheRes[CACHE_SIZE];
static uint8_t cacheValid[CACHE_SIZE];
static uint8_t rangeBuf[MAX_RANGE * HASH_BYTES];

#ifndef MAX_CLIENTS
#define MAX_CLIENTS 96
#endif
#ifndef MAX_CUSTOM
#define MAX_CUSTOM 200
#endif
static const uint32_t ACTIVITY_STEP_S = 3600;
static const int ACTIVITY_LEN = 24;   // 24 hourly counts per device, under 5 KB in all
struct Dev { uint32_t ip; uint8_t mac[6]; uint32_t blocked, allowed, lastSeen; Buckets<ACTIVITY_LEN> activity; };
Dev clients[MAX_CLIENTS]; int numClients = 0;

struct DomainSet {           // user-managed domains, persisted one per line
  const char* path;
  String dom[MAX_CUSTOM]; uint64_t hash[MAX_CUSTOM] = {}; int n = 0;
  explicit DomainSet(const char* file) : path(file) {}
};
DomainSet custom("/custom.txt");    // always blocked
DomainSet allowed("/allow.txt");    // never blocked (overrides every list)
#ifndef QUERY_LOG_SIZE
#define QUERY_LOG_SIZE 300   // about 116 bytes each, reserved at boot; shared fairly between devices
#endif
QueryLog<20> recentBlocked;           // kept apart so allowed traffic cannot push blocks out
QueryLog<QUERY_LOG_SIZE> queries;     // everything, for the Activity tab
static const int MAX_NAMES = 32;
struct DeviceName { uint8_t mac[6]; char name[NAME_MAX_LEN + 1]; };
DeviceName names[MAX_NAMES]; int numNames = 0;

BanList<32> banned;                   // devices refused all lookups, saved to /banned.txt
#ifndef RULE_MAX
#define RULE_MAX 100                  // about 108 bytes each
#endif
static Policy<RULE_MAX> policy;       // saved to /policy.bin
static GroupFilters filters;          // saved to /filters.bin
static uint32_t safeAddress[SAFE_COUNT];   // looked up while safe search is in use
static const IPAddress FAMILY_DNS(1, 1, 1, 3);   // Cloudflare: blocks adult sites and malware
static String timeZone;               // POSIX form, saved to /tz.txt; empty until chosen

// remote blocklist auto-update
String updateUrl = "";              // URL of a prebuilt blocklist.bin (e.g. GitHub release asset)
uint32_t updateIntervalH = 24;      // hours between auto-fetches
uint32_t lastCheckMs = 0;
String updateStatus = "never";

// WiFi provisioning (captive portal)
Preferences prefs;
DNSServer   dnsPortal;
String      portalOpts;             // <option> list of scanned networks, built once at portal start

// blocking pause (Pi-hole-style "disable for a while")
bool     blockingOn = true;
uint32_t resumeAt   = 0;            // millis() to auto-resume; 0 = paused indefinitely / not paused

// ---------- platform shims ----------
// DNS runs in its own task on the ESP32, so web, OTA and downloads cannot stall it.
// Rules: only the web side changes settings, and takes this lock to do it; the DNS side
// holds it while deciding and logging. Never hold it across network I/O.
#if defined(ESP8266)
struct StateGuard { StateGuard() {} ~StateGuard() {} };   // one thread: nothing to guard
#else
#include <mutex>
static std::mutex stateMutex;
struct StateGuard { std::lock_guard<std::mutex> held{stateMutex}; };
#endif

#if defined(ESP8266)
// The ESP8266EX has no internal temperature sensor. Same name/signature as the ESP32
// core's temperatureRead() so the stats JSON is identical on both boards.
static float temperatureRead() { return 0.0f; }
#endif
// 64-bit, unlike millis(), which wraps after 49 days and would fake a recent reboot.
static uint32_t uptimeSeconds() {
#if defined(ESP8266)
  return micros64() / 1000000ULL;
#else
  return esp_timer_get_time() / 1000000LL;
#endif
}

// ---------- hashing / matching ----------
static uint64_t fnv40(const char* s, size_t n) {
  uint64_t h = 0xcbf29ce484222325ULL;
  for (size_t i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 0x100000001b3ULL; }
  return h & HASH_MASK;
}
static inline uint64_t unpackHash(const uint8_t* b) {
  uint64_t v = 0;
  for (int k = 0; k < HASH_BYTES; k++) v |= (uint64_t)b[k] << (8 * k);
  return v;
}
static inline void packHash(uint64_t h, uint8_t* b) {
  for (int k = 0; k < HASH_BYTES; k++) { b[k] = (uint8_t)h; h >>= 8; }
}

static void clearCache() { for (int i = 0; i < CACHE_SIZE; i++) cacheValid[i] = 0; }
static void buildFlashIndex(uint32_t count) {
  if (!blocklist || count == 0) return;
  for (int i = 0; i < INDEX_ENTRIES; i++) {
    uint32_t pos = (uint32_t)((uint64_t)i * (count - 1) / (INDEX_ENTRIES - 1));
    blocklist.seek((uint32_t)pos * HASH_BYTES);
    blocklist.read(blIndex[i], HASH_BYTES);
  }
}
// numHashes == 0 means "DNS must not touch the flash list".
static void retireBlocklist() {
  StateGuard g; numHashes = 0;
  if (blocklist) blocklist.close();
}
static void reopenBlocklist() {
  retireBlocklist();
  blocklist = LittleFS.open(BLOCKLIST_PATH, "r");
  const uint32_t count = blocklist ? blocklist.size() / HASH_BYTES : 0;
  buildFlashIndex(count);                 // unlocked: lookups continue meanwhile
  StateGuard g; numHashes = count; clearCache();
}

static bool inFlash(uint64_t h) {
  if (numHashes == 0) return false;
  uint64_t first = unpackHash(blIndex[0]);
  uint64_t last  = unpackHash(blIndex[INDEX_ENTRIES - 1]);
  if (h < first || h > last) return false;

  int lo = 0, hi = INDEX_ENTRIES - 2, seg = 0;
  while (lo <= hi) {
    int mid = (lo + hi) >> 1;
    uint64_t midv = unpackHash(blIndex[mid]);
    if (midv < h) {
      seg = mid;
      lo = mid + 1;
    } else if (midv > h) {
      hi = mid - 1;
    } else {
      return true;
    }
  }

  uint32_t startPos = (uint32_t)((uint64_t)seg * (numHashes - 1) / (INDEX_ENTRIES - 1));
  uint32_t endPos   = (uint32_t)((uint64_t)(seg + 1) * (numHashes - 1) / (INDEX_ENTRIES - 1));
  if (endPos >= numHashes) endPos = numHashes - 1;
  uint32_t rangeCount = endPos - startPos + 1;
  if (rangeCount > (uint32_t)MAX_RANGE) rangeCount = MAX_RANGE;

  blocklist.seek((uint32_t)startPos * HASH_BYTES);
  blocklist.read(rangeBuf, (uint32_t)rangeCount * HASH_BYTES);

  for (uint32_t i = 0; i < rangeCount; i++) {
    uint64_t v = unpackHash(rangeBuf + i * HASH_BYTES);
    if (v == h) return true;
    if (v > h) break;
  }
  return false;
}

static bool contains(const DomainSet& set, uint64_t h) { for (int i = 0; i < set.n; i++) if (set.hash[i] == h) return true; return false; }

// Only flash results are cached: the flash list only changes via reopenBlocklist(), which
// rebuilds the index and clears the cache. Custom domains change at runtime, so they're
// checked uncached (a short linear scan) to avoid serving stale answers.
static bool isBlockedHash(uint64_t h) {
  if (contains(custom, h)) return true;
  uint32_t slot = h & (CACHE_SIZE - 1);
  if (cacheValid[slot]) {
    uint8_t want[HASH_BYTES]; packHash(h, want);
    bool same = true;
    for (int k = 0; k < HASH_BYTES; k++) if (cacheKey[slot][k] != want[k]) { same = false; break; }
    if (same) return cacheRes[slot] != 0;
  }
  bool res = inFlash(h);
  cacheValid[slot] = 1;
  cacheRes[slot] = res ? 1 : 0;
  packHash(h, cacheKey[slot]);
  return res;
}

static bool isBlocked(const char* domain) {
  const char* p = domain;
  while (p && *p) {
    uint64_t h = fnv40(p, strlen(p));
    if (isBlockedHash(h)) return true;
    const char* dot = strchr(p, '.'); if (!dot) break;
    const char* next = dot + 1; if (!strchr(next, '.')) break; p = next;
  }
  return false;
}

// An allowed domain also allows its subdomains, mirroring how blocking matches.
static bool isAllowed(const char* domain) {
  if (!allowed.n) return false;                    // the usual case costs one compare
  for (const char* p = domain; p && *p;) {
    if (contains(allowed, fnv40(p, strlen(p)))) return true;
    const char* dot = strchr(p, '.'); p = dot ? dot + 1 : nullptr;
  }
  return false;
}

// ---------- persistence ----------
static void saveSet(const DomainSet& set) {
  File f = LittleFS.open(set.path, "w"); if (!f) return;
  for (int i = 0; i < set.n; i++) f.println(set.dom[i]);
  f.close();
}
static int indexIn(const DomainSet& set, const char* d) {
  for (int i = 0; i < set.n; i++) if (set.dom[i] == d) return i;
  return -1;
}
static bool removeDomain(DomainSet& set, const String& raw) {
  char d[DOMAIN_MAX + 1];
  if (!normalizeDomain(raw.c_str(), d)) return false;
  int i = indexIn(set, d); if (i < 0) return false;
  { StateGuard g;
    for (; i < set.n - 1; i++) { set.dom[i] = set.dom[i + 1]; set.hash[i] = set.hash[i + 1]; }
    set.n--; }
  saveSet(set); return true;
}
static bool insertDomain(DomainSet& set, const String& raw) {   // RAM only
  char d[DOMAIN_MAX + 1];
  if (!normalizeDomain(raw.c_str(), d) || set.n >= MAX_CUSTOM) return false;
  if (indexIn(set, d) >= 0) return true;
  StateGuard g;
  set.dom[set.n] = d; set.hash[set.n] = fnv40(d, strlen(d)); set.n++; return true;
}
static bool addDomain(DomainSet& set, const String& raw) {
  if (!insertDomain(set, raw)) return false;
  saveSet(set); return true;
}
static void loadSet(DomainSet& set) {
  set.n = 0; File f = LittleFS.open(set.path, "r"); if (!f) return;
  while (f.available() && set.n < MAX_CUSTOM) { String l = f.readStringUntil('\n'); l.trim(); insertDomain(set, l); }
  f.close();
}

// ---------- device names (by MAC, so they survive IP changes) ----------
static int nameIndex(const uint8_t* mac) {
  for (int i = 0; i < numNames; i++) if (!memcmp(names[i].mac, mac, 6)) return i;
  return -1;
}
static void saveNames() {
  File f = LittleFS.open("/names.bin", "w"); if (!f) return;
  f.write((const uint8_t*)names, numNames * sizeof(DeviceName));
  f.close();
}
static void loadNames() {
  numNames = 0; File f = LittleFS.open("/names.bin", "r"); if (!f) return;
  while (numNames < MAX_NAMES && f.read((uint8_t*)&names[numNames], sizeof(DeviceName)) == sizeof(DeviceName)) {
    names[numNames].name[NAME_MAX_LEN] = 0; numNames++;
  }
  f.close();
}
static bool setName(const uint8_t* mac, const String& raw) {   // empty name removes
  char name[NAME_MAX_LEN + 1]; cleanName(raw.c_str(), name);
  int i = nameIndex(mac);
  if (!*name) { if (i >= 0) { names[i] = names[--numNames]; saveNames(); } return true; }
  if (i < 0) { if (numNames >= MAX_NAMES) return false; i = numNames++; memcpy(names[i].mac, mac, 6); }
  memcpy(names[i].name, name, sizeof(name)); saveNames(); return true;
}
// One ban per line: "IP" or "IP aa:bb:cc:dd:ee:ff".
static String macStr(const uint8_t* m) { char s[18]; snprintf(s, sizeof(s), "%02x:%02x:%02x:%02x:%02x:%02x", m[0],m[1],m[2],m[3],m[4],m[5]); return String(s); }
static void loadBanned() {
  File f = LittleFS.open("/banned.txt", "r"); if (!f) return;
  while (f.available()) {
    String l = f.readStringUntil('\n'); l.trim(); IPAddress ip;
    const int sp = l.indexOf(' ');
    uint8_t mac[6] = {};
    if (sp > 0 && !parseMac(l.c_str() + sp + 1, mac)) memset(mac, 0, 6);
    if (l.length() && ip.fromString(sp > 0 ? l.substring(0, sp) : l)) banned.add(mac, (uint32_t)ip);
  }
  f.close();
}
static void saveBanned() {                     // web side only, the single writer: no lock to read
  File f = LittleFS.open("/banned.txt", "w"); if (!f) return;
  for (int i = 0; i < banned.size(); i++) {
    const Ban& b = banned.at(i);
    f.print(IPAddress(b.ip).toString());
    if (macKnown(b.mac)) { f.print(' '); f.print(macStr(b.mac)); }
    f.println();
  }
  f.close();
}

// ---------- groups and rules ----------
static const char* POLICY_PATH = "/policy.bin";
static void loadPolicy() {                     // a file of another size is from another build
  File f = LittleFS.open(POLICY_PATH, "r"); if (!f) return;
  if (f.size() == sizeof(policy)) {
    if (f.read((uint8_t*)&policy, sizeof(policy)) != sizeof(policy) || !policy.valid()) policy = Policy<RULE_MAX>();
  } else if (f.size() == sizeof(PolicyV1<RULE_MAX>)) {          // written before schedules
    PolicyV1<RULE_MAX>* old = (PolicyV1<RULE_MAX>*)malloc(sizeof(PolicyV1<RULE_MAX>));
    if (old && (f.read((uint8_t*)old, sizeof(*old)) != sizeof(*old) || !policy.import(*old))) policy = Policy<RULE_MAX>();
    free(old);
  }
  f.close();
}
static bool savePolicy() {                     // web side only; replaced atomically
  File f = LittleFS.open("/policy.new", "w"); if (!f) return false;
  const bool whole = f.write((const uint8_t*)&policy, sizeof(policy)) == sizeof(policy);
  f.close();
  return whole && LittleFS.rename("/policy.new", POLICY_PATH);
}

// ---------- history for the graphs ----------
#ifndef HISTORY_LEN
#define HISTORY_LEN 288               // 24 hours of 5-minute samples, under 2 KB
#endif
static const uint32_t HISTORY_STEP_S = 300;
static History<HISTORY_LEN> history;  // RAM only: starts empty after a restart
static uint32_t sampledAtMs = 0;

static void loadFilters() {
  File f = LittleFS.open("/filters.bin", "r"); if (!f) return;
  if (f.size() != sizeof(filters) || f.read((uint8_t*)&filters, sizeof(filters)) != sizeof(filters)) filters = GroupFilters{};
  f.close();
}
static bool saveFilters() {
  File f = LittleFS.open("/filters.bin", "w"); if (!f) return false;
  const bool whole = f.write((const uint8_t*)&filters, sizeof(filters)) == sizeof(filters);
  f.close();
  return whole;
}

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
#if !defined(ESP8266)
  static char router[16];                      // SNTP keeps the pointer
  strlcpy(router, WiFi.gatewayIP().toString().c_str(), sizeof(router));
  configTzTime(timeZone.length() ? timeZone.c_str() : "UTC0", router, "pool.ntp.org", "time.google.com");
#endif
  applyZone();
}

// ---------- client table ----------
static void getMac(uint32_t ip, uint8_t* mac) {
  memset(mac, 0, 6);
#if !defined(ESP8266)
  ip4_addr_t ipa; ipa.addr = ip;
  struct eth_addr* eth = nullptr; const ip4_addr_t* ipret = nullptr;
  for (struct netif* nif = netif_list; nif; nif = nif->next)
    if (etharp_find_addr(nif, &ipa, &eth, &ipret) >= 0 && eth) { memcpy(mac, eth->addr, 6); return; }
#else
  (void)ip;   // the ESP8266 exposes no ARP table; clients are identified by IP
#endif
}
static Dev* getClient(uint32_t ip) {          // never fails: a full table forgets the quietest
  const uint32_t now = millis();
  int slot = 0;
  for (int i = 0; i < numClients; i++) {
    if (clients[i].ip == ip) {
      clients[i].lastSeen = now;
      uint8_t mac[6]; getMac(ip, mac);       // it may arrive late, or the address change hands
      if (macKnown(mac)) memcpy(clients[i].mac, mac, 6);
      return &clients[i];
    }
    if (now - clients[i].lastSeen > now - clients[slot].lastSeen) slot = i;
  }
  if (numClients < MAX_CLIENTS) slot = numClients++;
  Dev* c = &clients[slot];
  c->ip = ip; c->blocked = c->allowed = 0; c->lastSeen = now; c->activity = {};
  getMac(ip, c->mac); return c;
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
  File f = LittleFS.open("/upstream.cfg", "w"); if (!f) return;
  f.println(upstreamMode == UP_ROUTER ? String("router") : upstreamSaved.toString()); f.close();
}

// ---------- DNS ----------
static size_t parseQuery(const uint8_t* pkt, int len, char* out, uint16_t* qtype, int* qend) {
  if (len < 13) return 0; int i = 12; size_t o = 0;
  while (i < len) { uint8_t l = pkt[i++]; if (l == 0) break; if (l & 0xC0) return 0;
    if (o + l + 1 >= 250 || i + l > len) return 0; if (o) out[o++] = '.';
    for (uint8_t k = 0; k < l; k++) out[o++] = tolower(pkt[i++]); }
  out[o] = 0; if (i + 4 > len) return 0; *qtype = (pkt[i] << 8) | pkt[i + 1]; *qend = i + 4;
  if (o > 4 && strncmp(out, "www.", 4) == 0) { memmove(out, out + 4, o - 3); o -= 4; }
  return o;
}
// Answers an A lookup with `ip` (blocked: 0.0.0.0); any other type gets no records.
static int buildAnswer(int qend, uint16_t qtype, uint32_t ip = 0) {
  buf[2] = 0x81; buf[3] = 0x80; buf[6] = 0; buf[7] = (qtype == 1) ? 1 : 0; buf[8] = 0; buf[9] = 0; buf[10] = 0; buf[11] = 0;
  if (qtype != 1) return qend;
  // TTL 60 s: an unblock or unban takes effect within a minute.
  const uint8_t ans[] = {0xC0,0x0C, 0,1, 0,1, 0,0,0,60, 0,4, 0,0,0,0};
  memcpy(buf + qend, ans, sizeof(ans)); memcpy(buf + qend + sizeof(ans) - 4, &ip, 4);
  return qend + sizeof(ans);
}
// SERVFAIL: the device asks again shortly.
static int buildFailure(int qend) {
  buildAnswer(qend, 0);              // no records
  buf[3] = 0x82;
  return qend;
}
// Forwarding never waits: the query is remembered and its reply relayed when it arrives.
static const int MAX_UDP_REPLY = 1460;   // longer replies are cut, and flagged as truncated
static const int MAX_QUERY = 512;        // queries are tiny; anything longer is dropped
#ifndef MAX_PENDING
#define MAX_PENDING 64         // lookups awaiting the resolver
#endif
static PendingTable<MAX_PENDING> pending;
static int peakWaiting = 0;            // the busiest moment since restart

// One datagram from either side: a client's query, or (upstream) the resolver's reply.
struct Packet { IPAddress from; uint16_t port; bool upstream; };

#if defined(ESP8266)
static void reply(const IPAddress& to, uint16_t port, int len) {
  dnsServer.beginPacket(to, port); dnsServer.write(buf, len); dnsServer.endPacket();
}
static void sendUpstream(const IPAddress& to, int len) {
  upstreamCli.beginPacket(to, UPSTREAM_PORT); upstreamCli.write(buf, len); upstreamCli.endPacket();
}
static void listenDns() { dnsServer.begin(DNS_PORT); upstreamCli.begin(0); }
// Copies the next waiting datagram into buf; 0 when there is none.
static int nextPacket(Packet& p) {
  p.upstream = upstreamCli.parsePacket() > 0;
  if (!p.upstream && dnsServer.parsePacket() <= 0) return 0;
  WiFiUDP& s = p.upstream ? upstreamCli : dnsServer;
  p.from = s.remoteIP(); p.port = s.remotePort();
  const int n = s.read(buf, sizeof(buf));
  s.flush();                                   // an oversized datagram can't strand the rest
  return n;
}
#else
// The prebuilt IP stack keeps only six unread datagrams per socket, so bursts of queries,
// and of the resolver's replies, were lost. A small task above the stack's priority moves
// each one into a longer buffer the moment it lands.
static const size_t INBOX_BYTES = 8192;        // about a hundred queries; RAM is better left to the network
struct Stored { uint32_t ip; uint16_t port; uint8_t upstream; uint8_t data[MAX_UDP_REPLY + 1]; };
static MessageBufferHandle_t inbox;            // one writer (receiveTask), one reader (dnsTask)
static int dnsSock = -1, upSock = -1;

static void receiveTask(void*) {
  static Stored in;
  for (;;) {
    fd_set ready; FD_ZERO(&ready); FD_SET(dnsSock, &ready); FD_SET(upSock, &ready);
    if (lwip_select((dnsSock > upSock ? dnsSock : upSock) + 1, &ready, nullptr, nullptr, nullptr) <= 0) { vTaskDelay(1); continue; }
    for (const int sock : {dnsSock, upSock}) {
      if (!FD_ISSET(sock, &ready)) continue;
      sockaddr_in from = {}; socklen_t size = sizeof(from);
      const int n = lwip_recvfrom(sock, in.data, sizeof(in.data), MSG_DONTWAIT, (sockaddr*)&from, &size);
      if (n <= 0) continue;
      in.ip = from.sin_addr.s_addr; in.port = ntohs(from.sin_port); in.upstream = sock == upSock;
      xMessageBufferSend(inbox, &in, offsetof(Stored, data) + n, 0);   // full: drop, the client retries
    }
  }
}
static void sendTo(int sock, const IPAddress& to, uint16_t port, int len) {
  sockaddr_in a = {};
  a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = (uint32_t)to;
  lwip_sendto(sock, buf, len, 0, (sockaddr*)&a, sizeof(a));
}
static void reply(const IPAddress& to, uint16_t port, int len) { sendTo(dnsSock, to, port, len); }
static void sendUpstream(const IPAddress& to, int len) { sendTo(upSock, to, UPSTREAM_PORT, len); }
static int openUdp(uint16_t port) {            // port 0 = any free one
  const int sock = lwip_socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a = {};
  a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_ANY);
  return sock >= 0 && lwip_bind(sock, (sockaddr*)&a, sizeof(a)) == 0 ? sock : -1;
}
static void listenDns() {
  dnsSock = openUdp(DNS_PORT); upSock = openUdp(0);
  inbox = xMessageBufferCreate(INBOX_BYTES);
  if (dnsSock < 0 || upSock < 0 || !inbox ||
      xTaskCreate(receiveTask, "dnsrx", 3072, nullptr, ESP_TASK_TCPIP_PRIO + 1, nullptr) != pdPASS) {
    Serial.println("DNS listen FAILED"); delay(3000); ESP.restart();
  }
}
static int nextPacket(Packet& p) {
  static Stored in;
  const size_t got = xMessageBufferReceive(inbox, &in, sizeof(in), 0);
  if (got <= offsetof(Stored, data)) return 0;
  const int n = got - offsetof(Stored, data);
  p.from = IPAddress(in.ip); p.port = in.port; p.upstream = in.upstream;
  memcpy(buf, in.data, n);
  return n;
}
#endif

static void forwardUpstream(int qlen, int qend, const IPAddress& cip, uint16_t cport, const IPAddress& upstream) {
#if defined(ESP8266)
  const uint16_t wid = (uint16_t)ESP.random();   // the ESP8266 core's EspClass has random()
#else
  const uint16_t wid = (uint16_t)esp_random();    // ESP32's EspClass has no random()
#endif
  const uint16_t cid = (uint16_t)((buf[0] << 8) | buf[1]);
  pending.add(wid, cid, (uint32_t)cip, cport, buf + 12, qend - 12, millis());
  buf[0] = wid >> 8; buf[1] = wid & 0xFF;
  const int waiting = pending.waiting(millis());
  if (waiting > peakWaiting) peakWaiting = waiting;
  sendUpstream(upstream, qlen);
}
static void learnSafeAddress(const PendingQuery& q, int n);
// The board looks up the restricted addresses itself, without waiting for the answer.
static int nameQuestion(const char* name, uint8_t* out) {   // the question for an A record
  int n = 0;
  for (const char* label = name; *label;) {
    const char* dot = strchr(label, '.');
    const int len = dot ? dot - label : strlen(label);
    out[n++] = len; memcpy(out + n, label, len); n += len;
    label += len + (dot ? 1 : 0);
  }
  const uint8_t tail[] = {0, 0, 1, 0, 1};
  memcpy(out + n, tail, sizeof(tail));
  return n + sizeof(tail);
}
static void refreshSafeAddresses() {
  static uint32_t lastMs = 0;
  IPAddress upstream;
  {
    StateGuard g;
    if (!filters.any(FILTER_SAFE_SEARCH)) return;
    bool known = true;
    for (int i = 0; i < SAFE_COUNT; i++) known &= safeAddress[i] || SAFE_TARGETS[i].fallback;
    if (lastMs && millis() - lastMs < (known ? 3600000UL : 10000UL)) return;
    upstream = upstreamDns;
  }
  lastMs = millis() | 1;
  for (int i = 0; i < SAFE_COUNT; i++) {
    memset(buf, 0, 12); buf[2] = 1; buf[5] = 1;            // recursion wanted, one question
    const int qlen = 12 + nameQuestion(SAFE_TARGETS[i].name, buf + 12);
    forwardUpstream(qlen, qlen, IPAddress((uint32_t)0), 0, upstream);
  }
}
static void learnSafeAddress(const PendingQuery& q, int n) {
  const uint32_t ip = firstAddress(buf, n, q.questionLen);
  uint8_t question[64];
  for (int i = 0; ip && i < SAFE_COUNT; i++)
    if (nameQuestion(SAFE_TARGETS[i].name, question) == q.questionLen && !memcmp(question, buf + 12, q.questionLen)) {
      StateGuard g; safeAddress[i] = ip;
    }
}
// Only a reply from the resolver, carrying an ID and question we sent, is relayed.
static void relayReply(const Packet& p, int n) {
  IPAddress upstream;
  { StateGuard g; upstream = upstreamDns; }
  PendingQuery q;
  if ((p.from != upstream && p.from != FAMILY_DNS) || p.port != UPSTREAM_PORT || !pending.take(buf, n, millis(), q)) return;
  if (!q.ip) { learnSafeAddress(q, n); return; }   // our own lookup: nobody to relay to
  if (n >= MAX_UDP_REPLY) n = truncateReply(buf, q.questionLen);
  buf[0] = q.clientId >> 8; buf[1] = q.clientId & 0xFF;
  reply(IPAddress(q.ip), q.port, n);
}
static void answerQuery(const Packet& p, int qlen) {
  const IPAddress cip = p.from; const uint16_t cport = p.port;
  if (qlen < 13 || qlen > MAX_QUERY || !isPlainQuery(buf, qlen)) return;
  char domain[256]; uint16_t qtype = 0; int qend = qlen;
  size_t dl = parseQuery(buf, qlen, domain, &qtype, &qend);
  bool blocked; IPAddress upstream;
  uint32_t safeIp = 0;
  bool safePending = false;           // restricted, but its address is not known yet
  {
    StateGuard g;
    Dev* c = getClient((uint32_t)cip);
    // Family rules: they beat both lists and stay on while blocking is paused.
    const Verdict rule = policy.ruleCount() ? policy.judge(c->mac, dl ? domain : "", clockNow()) : Verdict::None;
    bool ban = rule == Verdict::Banned || banned.has(c->mac, (uint32_t)cip);
    bool ruled = !ban && rule == Verdict::Blocked;
    bool listed = !ban && rule == Verdict::None && blockingOn && dl && !isAllowed(domain) && (numHashes || custom.n) && isBlocked(domain);
    blocked = ban || ruled || listed;
    if (dl) queries.add(domain, (uint32_t)cip, blocked, millis());
    if (listed) recentBlocked.add(domain, (uint32_t)cip, true, millis());
    if (blocked) { totalBlocked++; c->blocked++; }
    else         { totalAllowed++; c->allowed++; }
    c->activity.count();
    upstream = upstreamDns;
    // Group filters. They stay on while paused; an Allow rule skips the family resolver.
    const uint8_t filter = blocked ? 0 : filters.get(policy.groupOf(c->mac));
    if (filter & FILTER_SAFE_SEARCH && (qtype == 1 || qtype == 28 || qtype == 65)) {   // A, AAAA, HTTPS
      const int t = safeTarget(domain);
      if (t >= 0) {
        safeIp = safeAddress[t] ? safeAddress[t] : SAFE_TARGETS[t].fallback;
        safePending = !safeIp;
      }
    }
    if (filter & FILTER_FAMILY && rule != Verdict::Allowed) upstream = FAMILY_DNS;
  }
  if (blocked) reply(cip, cport, buildAnswer(qend, qtype));
  else if (safeIp) reply(cip, cport, buildAnswer(qend, qtype, safeIp));
  else if (safePending) reply(cip, cport, buildFailure(qend));   // never the unrestricted address
  else forwardUpstream(qlen, qend, cip, cport, upstream);
}
// Drain a whole burst per call (capped) instead of one datagram per call.
static bool handleDns() {
  refreshSafeAddresses();
  bool did = false;
  for (int budget = 0; budget < 64; budget++) {
    Packet p;
    const int n = nextPacket(p); if (n <= 0) break;
    did = true;
    if (p.upstream) relayReply(p, n);
    else answerQuery(p, n);
  }
  return did;
}
#if !defined(ESP8266)
// Above loop()'s priority: a stuck web request cannot delay a lookup. It must still sleep
// after every bounded pass, or a flood of queries would starve loop() (web, OTA, BOOT).
static void dnsTask(void*) {
  for (;;) { handleDns(); vTaskDelay(1); }
}
#endif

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
static const uint32_t OTA_CLIENT = 1;   // lockout key for OTA (never a real client address)
enum class Login { Ok, NoPassword, Locked, Denied };

static Login checkLogin() {
  if (!hasAdminPassword()) return Login::NoPassword;      // nothing stored = nothing allowed
  const uint32_t ip = (uint32_t)web.client().remoteIP();
  if (lockouts.isLocked(ip, millis())) return Login::Locked;
  if (!web.hasHeader("Authorization")) return Login::Denied;   // a browser's first try: not a failure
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

// Domains in a log entry passed normalizeDomain(), so they need no JSON escaping.
template <typename E>
static String entryJson(const E& e) {
  return String("{\"d\":\"") + e.domain + "\",\"ip\":\"" + IPAddress(e.ip).toString() + "\",\"b\":" + (e.blocked ? 1 : 0) +
         ",\"n\":" + e.count + ",\"ago\":" + (millis() - e.when) / 1000 + "}";
}
// Replies go out in pieces of about 1 KB, so no big string is ever built on the heap.
// Each element is formatted under the lock and sent outside it.
struct Chunked {
  String buf;
  void begin(const char* first) {
    web.setContentLength(CONTENT_LENGTH_UNKNOWN);
    web.send(200, "application/json", "");
    buf = first;
  }
  void add(const String& s) {
    buf += s;
    if (buf.length() >= 1024) { web.sendContent(buf); buf = ""; }
  }
  void end() {
    if (buf.length()) web.sendContent(buf);
    web.sendContent("");
    buf = "";
  }
  template <typename F> void array(F item) {   // item(i, out) returns false past the end
    for (int i = 0;; i++) {
      String s;
      { StateGuard g; if (!item(i, s)) break; }
      add(i ? "," + s : s);
    }
  }
};
static void handleQueries() {
  if (!requireLogin()) return;
  Chunked out;
  out.begin("[");
  out.array([](int i, String& s) { if (i >= queries.size()) return false; s = entryJson(queries.at(i)); return true; });
  out.add("]");
  out.end();
}
static bool setItem(const DomainSet& set, int i, String& s) {
  if (i >= set.n) return false;
  s = "\"" + jesc(set.dom[i]) + "\"";
  return true;
}
static bool clientItem(int i, String& s) {
  if (i >= numClients) return false;
  const Dev& c = clients[i];
  const int n = nameIndex(c.mac);
  s = "{\"ip\":\"" + IPAddress(c.ip).toString() + "\",\"name\":\"" + (n >= 0 ? jesc(names[n].name) : String()) +
      "\",\"mac\":\"" + macStr(c.mac) + "\",\"blocked\":" + c.blocked + ",\"allowed\":" + c.allowed +
      ",\"banned\":" + (banned.has(c.mac, c.ip) ? "true" : "false") + ",\"group\":" + policy.groupOf(c.mac) + ",\"ruled\":" + (policy.banned(c.mac, clockNow()) ? "true" : "false") + "}";
  return true;
}
static String groupsJson() {                   // at most GROUP_MAX short entries
  String j;
  for (int id = 1; id <= GROUP_MAX; id++)
    if (policy.exists(id)) j += String(j.length() ? "," : "") + "{\"id\":" + id + ",\"filter\":" + filters.get(id) + ",\"name\":\"" + jesc(policy.groupName(id)) + "\"}";
  return j;
}
static bool ruleItem(int i, String& s) {
  if (i >= policy.ruleCount()) return false;
  const Rule& r = policy.ruleAt(i);
  const Schedule& w = r.when;
  s = String("{\"id\":") + r.id + ",\"a\":" + (int)r.action + ",\"g\":" + r.group + ",\"mac\":\"" + (r.group ? String() : macStr(r.mac)) +
      "\",\"d\":\"" + r.domain + "\",\"days\":" + w.days + ",\"start\":" + w.start + ",\"end\":" + w.end +
      ",\"from\":" + w.from + ",\"until\":" + w.until +
      ",\"on\":" + (w.covers(clockNow(), r.action != Action::Allow) ? "true" : "false") + "}";
  return true;
}
static String clockJson() {                    // call with the state lock held
  const Clock c = clockNow();
  static const char* const DAY[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  char now[12] = "";
  if (c.set && c.local) snprintf(now, sizeof(now), "%s %02u:%02u", DAY[c.day], c.minute / 60, c.minute % 60);
  return String("\"clock\":\"") + now + "\",\"clockSet\":" + (c.set ? "true" : "false") + ",\"tz\":\"" + jesc(timeZone.c_str()) + "\"";
}
static bool historyItem(int i, String& s) {
  if (i >= history.size()) return false;
  const Sample& h = history.at(i);
  s = String("[") + h.blocked + "," + h.allowed + "]";
  return true;
}
static void handleHistory() {                  // /history.json, oldest sample first
  if (!requireLogin()) return;
  const String head = String("{\"step\":") + HISTORY_STEP_S + ",\"age\":" + (millis() - sampledAtMs) / 1000 + ",\"points\":[";
  Chunked out;
  out.begin(head.c_str());
  out.array(historyItem);
  out.add("]}");
  out.end();
}
static bool activityItem(int i, String& s) {
  if (i >= numClients) return false;
  s = "{\"ip\":\"" + IPAddress(clients[i].ip).toString() + "\",\"n\":[";
  for (int b = 0; b < ACTIVITY_LEN; b++) { if (b) s += ','; s += clients[i].activity.n[b]; }
  s += "]}";
  return true;
}
static void handleActivity() {                 // /activity.json: lookups per device over time
  if (!requireLogin()) return;
  const String head = String("{\"step\":") + ACTIVITY_STEP_S + ",\"devices\":[";
  Chunked out;
  out.begin(head.c_str());
  out.array(activityItem);
  out.add("]}");
  out.end();
}
static void shiftActivity() {                  // called from loop()
  // Columns follow clock hours once the time is known, hours since start until then.
  static uint32_t hour = 0;
  static bool byClock = false;
  const time_t t = time(nullptr);
  const bool set = t > 1700000000;
  const uint32_t now = (set ? (uint32_t)t : millis() / 1000) / ACTIVITY_STEP_S;
  if (set != byClock) { byClock = set; hour = now; }   // the time just arrived: keep the counts
  if (now == hour) return;
  hour = now;
  StateGuard g;
  for (int i = 0; i < numClients; i++) clients[i].activity.shift();
}
#if defined(ESP8266)
static const uint32_t TOTAL_RAM = 81920;
static uint32_t lowestHeap() { return ESP.getFreeHeap(); }   // the core keeps no low mark
#else
static const uint32_t TOTAL_RAM = 327680;
static uint32_t lowestHeap() { return ESP.getMinFreeHeap(); }
#endif
// Called from loop(): records what happened since the previous sample.
static void sampleHistory() {
  static uint32_t lastBlocked = 0, lastAllowed = 0;
  if (millis() - sampledAtMs < HISTORY_STEP_S * 1000UL) return;
  sampledAtMs = millis();
  StateGuard g;
  history.add(totalBlocked - lastBlocked, totalAllowed - lastAllowed);
  lastBlocked = totalBlocked; lastAllowed = totalAllowed;
}
static void handleStats() {
  if (!requireLogin()) return;
  const uint32_t up = uptimeSeconds();
  char ut[24]; snprintf(ut, sizeof(ut), "%lud %luh %lum", (unsigned long)(up/86400), (unsigned long)((up%86400)/3600), (unsigned long)((up%3600)/60));
  String head;
  {
    StateGuard g;
    head = "{\"ip\":\"" + WiFi.localIP().toString() + "\",\"blocked\":" + totalBlocked + ",\"allowed\":" + totalAllowed +
           ",\"domains\":" + numHashes + ",\"rssi\":" + WiFi.RSSI() + ",\"ap\":\"" + WiFi.BSSIDstr() + "\",\"channel\":" + WiFi.channel() + ",\"temp\":" + String(temperatureRead(), 1) +
           ",\"heap\":" + ESP.getFreeHeap() + ",\"minHeap\":" + lowestHeap() + ",\"totalRam\":" + TOTAL_RAM + ",\"maxDevices\":" + MAX_CLIENTS + ",\"peakWaiting\":" + peakWaiting + ",\"maxWaiting\":" + MAX_PENDING + ",\"uptime\":\"" + ut + "\",\"up\":" + up +
           ",\"dns\":\"" + upstreamDns.toString() + "\",\"dnsSource\":\"" + upstreamSource + "\"" +
           ",\"upurl\":\"" + jesc(updateUrl) + "\",\"upiv\":" + updateIntervalH + ",\"upstat\":\"" + jesc(updateStatus) + "\"" +
           ",\"blocking\":" + (blockingOn ? "true" : "false") +
           ",\"resumeIn\":" + (uint32_t)(!blockingOn && resumeAt ? (resumeAt - millis()) / 1000 : 0) +
           ",\"clients\":[";
  }
  Chunked out;
  out.begin(head.c_str());
  out.array(clientItem);
  String groups;
  String clockPart;
  { StateGuard g; groups = groupsJson(); clockPart = clockJson(); }
  out.add("]," + clockPart + ",\"groups\":[" + groups + "],\"rules\":[");
  out.array(ruleItem);
  out.add("],\"custom\":[");
  out.array([](int i, String& s) { return setItem(custom, i, s); });
  out.add("],\"allow\":[");
  out.array([](int i, String& s) { return setItem(allowed, i, s); });
  out.add("],\"recent\":[");
  out.array([](int i, String& s) { if (i >= recentBlocked.size()) return false; s = entryJson(recentBlocked.at(i)); return true; });
  out.add("]}");
  out.end();
}
// Upstream shipped every state-changing/OTA endpoint with zero authentication —
// anyone on the LAN could reflash firmware or rewrite the blocklist. Gate them.
//
// Basic Auth alone isn't enough here: these are GET endpoints with side effects,
// and browsers auto-attach cached Basic Auth credentials to *any* request to an
// already-authenticated origin — including one triggered by a completely
// unrelated page the victim's browser visits later (e.g. <img src="http://
// c3adblock.local/forgetwifi">). That's CSRF, and it defeats the LAN-attacker
// threat model entirely: the attacker doesn't need network access, just to get
// the victim's browser to fire one request. A custom header can't be attached
// by a plain <img>/<form> CSRF vector (only same-origin fetch() can set it, and
// that's exactly what the dashboard's own JS does), so requiring one blocks the
// drive-by case without needing TLS, cookies, or a token endpoint.
static const char* CSRF_HEADER = "X-Requested-With";
static const char* CSRF_VALUE  = "c3-adblock";
static bool requireAuth() {                 // state changes: CSRF header + login
  if (web.header(CSRF_HEADER) != CSRF_VALUE) { web.send(403, "text/plain", "missing CSRF header"); return false; }
  return requireLogin();
}
static void replyDone(bool ok) { web.send(ok ? 200 : 400, "text/plain", ok ? "ok" : "rejected: invalid value or list full"); }
// Applies a change under the lock, then saves it.
template <typename F> static void changePolicy(F change) {
  bool ok;
  { StateGuard g; ok = change(); }
  replyDone(ok && savePolicy());
}
static void handleGroup() {                    // /group?name=Kids  or  /group?del=1
  if (!requireAuth()) return;
  if (web.hasArg("del")) {                     // the next group to take this number starts unfiltered
    const int id = web.arg("del").toInt();
    bool cleared;
    { StateGuard g; cleared = policy.exists(id) && filters.set(id, 0); }
    if (cleared) saveFilters();
  }
  changePolicy([] { return web.hasArg("del") ? policy.removeGroup(web.arg("del").toInt()) : policy.addGroup(web.arg("name").c_str()) != 0; });
}
static void handleFilter() {                   // /filter?g=1&f=3  (1 = safe search, 2 = family)
  if (!requireAuth()) return;
  bool ok;
  { StateGuard g; const int id = web.arg("g").toInt(); ok = policy.exists(id) && web.hasArg("f") && filters.set(id, web.arg("f").toInt()); }
  replyDone(ok && saveFilters());
}
static void handleAssign() {                   // /assign?mac=..&g=1  (g=0 leaves)
  if (!requireAuth()) return;
  changePolicy([] { uint8_t mac[6]; return parseMac(web.arg("mac").c_str(), mac) && policy.assign(mac, web.arg("g").toInt()); });
}
// A whole number from the request, no larger than max; absent means 0.
static bool argNumber(const char* name, uint32_t max, uint32_t* out) {
  const String v = web.arg(name);
  char* end = nullptr;
  *out = v.length() ? strtoul(v.c_str(), &end, 10) : 0;
  return !v.length() || (isdigit((unsigned char)v[0]) && !*end && *out <= max);
}
static bool addRuleFromRequest() {             // call with the state lock held
  uint32_t a, g, days, start, stop, from, until;
  if (!web.hasArg("a") || !argNumber("a", 2, &a) || !argNumber("g", GROUP_MAX, &g) || !argNumber("days", 127, &days) ||
      !argNumber("start", 1439, &start) || !argNumber("end", 1439, &stop) ||
      !argNumber("from", UINT32_MAX, &from) || !argNumber("until", UINT32_MAX, &until)) return false;
  uint8_t mac[6] = {};
  if (!g && !parseMac(web.arg("mac").c_str(), mac)) return false;
  const Clock now = clockNow();
  if (now.set) {
    if (until && until <= now.epoch) return false;
    policy.purge(now.epoch);
  }
  const Schedule when = {(uint8_t)days, (uint16_t)start, (uint16_t)stop, from, until};
  return policy.addRule((Action)a, (int)g, mac, web.arg("d").c_str(), when);
}
static void handleRule() {                     // /rule?a=1&d=x.com&g=1&days=62&start=480&end=1080  or  /rule?del=7
  if (!requireAuth()) return;
  changePolicy([] { return web.hasArg("del") ? policy.removeRule(web.arg("del").toInt()) : addRuleFromRequest(); });
}
static void handleBrowserTime() {              // /time?t=epoch; only while no server has answered
  if (!requireAuth()) return;
  uint32_t t;
  bool ok = argNumber("t", UINT32_MAX, &t) && t > 1700000000;
  if (ok && time(nullptr) <= 1700000000) {
    const struct timeval tv = {(time_t)t, 0};
    ok = settimeofday(&tv, nullptr) == 0;
  }
  replyDone(ok);
}
static void handleTimeZone() {                 // /timezone?tz=PST8PDT,M3.2.0,M11.1.0
  if (!requireAuth()) return;
  const String z = web.arg("tz");
  if (!validZone(z.c_str())) { replyDone(false); return; }
  { StateGuard g; timeZone = z; applyZone(); }
  File f = LittleFS.open("/tz.txt", "w");
  const bool saved = f && f.print(z) == z.length();
  if (f) f.close();
  replyDone(saved);
}
static void handleBan() {
  if (!requireAuth()) return;
  IPAddress ip;
  bool ok = ip.fromString(web.arg("ip"));
  if (ok) { StateGuard g; ok = banned.toggle(getClient((uint32_t)ip)->mac, (uint32_t)ip); }
  if (ok) saveBanned();
  replyDone(ok);
}

// ---------- blocklist swap (shared by upload + remote fetch) ----------
// A new list is written to /blocklist.new and replaces the live one only after it checks
// out. The live list is never removed first: with no room for both, the update is refused
// and the list has to be loaded over USB (pio run -t uploadfs).
static size_t fsFree() {
#if defined(ESP8266)
  FSInfo i; LittleFS.info(i); return i.totalBytes - i.usedBytes;
#else
  return LittleFS.totalBytes() - LittleFS.usedBytes();
#endif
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

// ---------- OTA blocklist update (browser upload) ----------
static bool upOk = false;
static String upWhy;
static Login upLogin = Login::Denied;
static bool upAuthOk = false;
static File upFile;
static void handleUploadDone() {
  if (!upAuthOk) { refuseLogin(upLogin); return; }
  if (!requireAuth()) { upAuthOk = false; return; }      // the flag may be left from a broken request
  upAuthOk = false;                                    // one authorisation per upload
  upLogin = Login::Denied;
  web.send(upOk ? 200 : 500, "text/plain", upOk ? String("ok") : "rejected: " + upWhy);
}
static void handleUpload() {
  HTTPUpload& u = web.upload();
  switch (u.status) {
    case UPLOAD_FILE_START:
      upLogin = web.header(CSRF_HEADER) == CSRF_VALUE ? checkLogin() : Login::Denied;
      upAuthOk = upLogin == Login::Ok;
      if (!upAuthOk) { Serial.println("[ota] blocklist upload: auth/CSRF check failed"); break; }
      upOk = false; upWhy = "";
#if defined(ESP8266)
      if (!beginBlocklistSwap(0, upWhy)) break;       // size unknown here: estimated from the live list
#else
      if (!beginBlocklistSwap(web.clientContentLength(), upWhy)) break;
#endif
      upFile = LittleFS.open("/blocklist.new", "w");
      if (!upFile) upWhy = "fs open failed";
      Serial.printf("[ota] receiving %s\n", u.filename.c_str());
      break;
    case UPLOAD_FILE_WRITE:
      if (upAuthOk && upFile) upFile.write(u.buf, u.currentSize);
      break;
    case UPLOAD_FILE_END:
      if (!upAuthOk || !upFile) break;                 // upWhy already says why
      upFile.close();
      upOk = commitNewBlocklist(u.totalSize, upWhy);
      Serial.printf("[ota] %s -> %u domains\n", upOk ? "OK" : "REJECTED", numHashes);
      break;
    case UPLOAD_FILE_ABORTED:
      if (!upAuthOk) break;
      if (upFile) upFile.close();
      LittleFS.remove("/blocklist.new");
      upAuthOk = false;                                  // no reuse by a later request
      Serial.println("[ota] aborted");
      break;
  }
}

// ---------- remote blocklist auto-update ----------
static void loadUpdateCfg() {
  File f = LittleFS.open("/update.cfg", "r"); if (!f) return;
  updateUrl = f.readStringUntil('\n'); updateUrl.trim();
  String iv = f.readStringUntil('\n'); iv.trim(); if (iv.length()) updateIntervalH = iv.toInt();
  f.close(); if (updateIntervalH < 1) updateIntervalH = 1;
}
static void saveUpdateCfg() {
  File f = LittleFS.open("/update.cfg", "w"); if (!f) return;
  f.println(updateUrl); f.println(updateIntervalH); f.close();
}
#if !defined(ESP8266)
#include "update_roots.h"
#endif
static bool fetchBlocklist(String url) {
  url.trim(); if (!url.length()) { updateStatus = "no url set"; return false; }
  if (!url.startsWith("https://")) { updateStatus = "url must be https"; return false; }   // also covers old saved URLs
  Serial.printf("[remote] GET %s\n", url.c_str());
  WiFiClientSecure cs;
#if defined(ESP8266)
  // ESP8266 BearSSL: allowSelfSignedCerts() accepts ONLY self-signed certs, and
  // GitHub's release CDN serves a CA-signed chain -> that call would fail the
  // handshake. setInsecure() exists in this core and skips verification outright,
  // which is what the ESP32 build does (blocklist isn't secret).
  cs.setInsecure();
  cs.setBufferSizes(8192, 1024);   // trim BearSSL RAM (core default is 16384/512;
                                    // 2048 would overflow on a ~4 KB cert record)
#else
  cs.setCACert(UPDATE_ROOTS);      // reject forged servers
#endif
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
static const uint32_t UPDATE_WINDOW_MS = 300000;
static uint32_t updateUntil = 0;                        // 0 = closed
static bool updatesAllowed() { return updateUntil && (int32_t)(updateUntil - millis()) > 0; }

// ---------- firmware OTA (browser upload of firmware.bin -> reboot) ----------
static Login fwLogin = Login::Denied;
static bool fwAuthOk = false;
static void handleFwUpdateDone() {
  if (!fwAuthOk) {
    if (fwLogin == Login::Ok) web.send(403, "text/plain", "Tap the BOOT button on the board once (do not hold), then click Flash firmware again within 5 minutes.");
    else refuseLogin(fwLogin);
    fwLogin = Login::Denied;
    return;
  }
  if (!requireAuth()) { fwAuthOk = false; return; }      // the flag may be left from a broken request
  fwAuthOk = false;                                    // a later file-less POST must not reboot us
  fwLogin = Login::Denied;
  bool ok = !Update.hasError();
  web.send(ok ? 200 : 500, "text/plain", ok ? "ok, rebooting" : "firmware update failed");
  if (ok) { delay(300); ESP.restart(); }
}
static void handleFwUpload() {
  HTTPUpload& u = web.upload();
  if (u.status == UPLOAD_FILE_START) {
    fwLogin = web.header(CSRF_HEADER) == CSRF_VALUE ? checkLogin() : Login::Denied;
    fwAuthOk = fwLogin == Login::Ok && updatesAllowed();
    if (!fwAuthOk) { Serial.println("[fw-ota] rejected: login, CSRF or BOOT not pressed"); return; }
    Serial.printf("[fw-ota] %s\n", u.filename.c_str());
#if defined(ESP8266)
    // The ESP8266 Updater stages the image at (end of sketch space - size) and needs a
    // real size up front: UPDATE_SIZE_UNKNOWN overflows the sector rounding to 0, which
    // would stage the image on top of the LittleFS partition. Use the free sketch
    // space instead, exactly like the core's own WebUpdate example.
    uint32_t sz = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
    if (!Update.begin(sz)) Update.printError(Serial);
#else
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
#endif
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (!fwAuthOk) return;
    if (Update.write(u.buf, u.currentSize) != u.currentSize) Update.printError(Serial);
  } else if (u.status == UPLOAD_FILE_END) {
    if (!fwAuthOk) return;
    if (Update.end(true)) Serial.printf("[fw-ota] %u bytes OK\n", u.totalSize);
    else Update.printError(Serial);
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    if (!fwAuthOk) return;
#if defined(ESP8266)
    Update.end(false);   // the ESP8266 Updater has no abort(): end(false) resets the
                         // updater state without staging the image
#else
    Update.abort();
#endif
    fwAuthOk = false;                                    // no reuse by a later request
    Serial.println("[fw-ota] aborted");
  }
}

// ---------- factory reset: hold BOOT for 5 s while running ----------
// Not checked at power-on: holding BOOT then puts the chip in download mode.
#if defined(ESP8266)
static const int RESET_PIN = 0;     // ESP8266 FLASH button (GPIO0)
#elif CONFIG_IDF_TARGET_ESP32C3
static const int RESET_PIN = 9;     // C3 BOOT button
#else
static const int RESET_PIN = 0;     // classic ESP32 BOOT button (GPIO9 is a flash pin there)
#endif
static void forgetWiFi() { prefs.begin("wifi", false); prefs.clear(); prefs.end(); }
static void pollResetButton() {
  static uint32_t since = 0;
  if (updateUntil && !updatesAllowed()) updateUntil = 0;   // expired; also survives millis() wrap
  if (digitalRead(RESET_PIN) != LOW) {
    if (since && (int32_t)(millis() - since) >= 50) {      // a short press, debounced
      updateUntil = (millis() + UPDATE_WINDOW_MS) | 1;
      Serial.println("[ota] network firmware updates open for 5 minutes");
    }
    since = 0; return;
  }
  if (!since) since = millis() | 1;
  else if (millis() - since >= 5000) {
    forgetWiFi(); clearAdminPassword();
    Serial.println("[reset] WiFi and admin password cleared; release BOOT");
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
#if !defined(ESP8266)
  // Mesh networks share one name: look at every channel and join the strongest point,
  // not the first one found. Costs a few seconds at startup.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
#endif
  WiFi.begin(ssid, pass);
#if defined(WIFI_TX_POWER) && !defined(ESP8266)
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
#if defined(ESP8266)
                       ESP.random()
#else
                       esp_random()
#endif
                       , HEX);
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(ap, code)) {                  // WPA2; never fall back to an open hotspot
    Serial.println("[setup] hotspot failed; restarting"); delay(3000); ESP.restart();
  }
#if !defined(ESP8266)
  WiFi.setTxPower(WIFI_POWER_8_5dBm);          // the phone is right next to it; also avoids the
#endif                                         // C3 SuperMini antenna quirk that hides the AP (#50)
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

void setup() {
  Serial.begin(115200); delay(300);
  Serial.println("\n[c3-adblock] booting");
#if defined(ESP8266)
  if (!LittleFS.begin()) Serial.println("LittleFS FAILED");  // ESP8266's begin() takes no args and auto-formats
#else
  if (!LittleFS.begin(true)) Serial.println("LittleFS FAILED");
#endif
  reopenBlocklist();
  Serial.printf("blocklist: %u domains\n", numHashes);
  loadSet(custom); loadSet(allowed); loadNames(); loadBanned(); loadPolicy(); loadFilters(); loadUpdateCfg(); upstreamLoad();
  Serial.printf("custom: %d, allowed: %d, banned: %d\n", custom.n, allowed.n, banned.size());
  Serial.printf("[mem] free heap %u bytes\n", (unsigned)ESP.getFreeHeap());

  pinMode(RESET_PIN, INPUT_PULLUP);
  loadAuth();

  if (!connectWiFi()) startConfigPortal();   // portal blocks + reboots on save; returns only when connected
  Serial.printf("WiFi up: %s\n", WiFi.localIP().toString().c_str());
  upstreamApply();                              // DHCP is up now (matters for "router" mode)
  startClock();                                 // needs the gateway's address
  Serial.printf("upstream DNS: %s (%s)\n", upstreamDns.toString().c_str(), upstreamSource);
  if (MDNS.begin("c3adblock")) { MDNS.addService("http", "tcp", 80); Serial.println("dashboard: http://c3adblock.local"); }

  if (!hasAdminPassword())
    Serial.println("[setup] no admin password: blocking works, changes are locked. Hold BOOT 5 s to set one.");

  listenDns();
#if defined(ESP8266)
  web.collectHeaders(CSRF_HEADER);       // ESP8266's collectHeaders is variadic
#else
  { const char* hdrs[] = { CSRF_HEADER }; web.collectHeaders(hdrs, 1); }
#endif  // needed for requireAuth()'s CSRF check
  web.on("/", []() {
    if (!requireLogin()) return;
    web.sendHeader("Content-Encoding", "gzip");
    web.send_P(200, "text/html", (PGM_P)PAGE_GZ, sizeof(PAGE_GZ));
  });
  web.on("/stats.json", handleStats);
  web.on("/queries.json", handleQueries);
  web.on("/history.json", handleHistory);
  web.on("/activity.json", handleActivity);
  web.on("/ban", handleBan);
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
    if (web.hasArg("h")) { updateIntervalH = web.arg("h").toInt(); if (updateIntervalH < 1) updateIntervalH = 1; }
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
  web.begin();
  if (hasAdminPassword()) {              // no password = no network flashing
    ArduinoOTA.setHostname("c3adblock");   // pio run -t upload --upload-port c3adblock.local
    ArduinoOTA.setPassword(adminPassword());
    ArduinoOTA.onError([](ota_error_t e) { if (e == OTA_AUTH_ERROR) lockouts.recordFailure(OTA_CLIENT, millis()); });
    ArduinoOTA.begin();
  }
#if !defined(ESP8266)
  if (xTaskCreate(dnsTask, "dns", 8192, nullptr, 2, nullptr) != pdPASS) { Serial.println("DNS task FAILED"); ESP.restart(); }
#endif
  Serial.printf("DNS :53 + dashboard :80%s up\n", hasAdminPassword() ? " + OTA" : "");
}

void loop() {
  pollResetButton();
  sampleHistory();
  shiftActivity();
  if (updatesAllowed() && hasAdminPassword() && !lockouts.isLocked(OTA_CLIENT, millis())) ArduinoOTA.handle();
  web.handleClient();
#if defined(ESP8266)
  bool busy = handleDns();
#else
  const bool busy = false;                 // DNS has its own task
#endif
  if (!blockingOn && resumeAt && (int32_t)(millis() - resumeAt) >= 0) { blockingOn = true; resumeAt = 0; }
  if (updateUrl.length()) {               // periodic remote blocklist auto-update
    uint32_t now = millis();
    if (lastCheckMs == 0) lastCheckMs = now;   // skip an immediate fetch on boot
    else if (now - lastCheckMs >= updateIntervalH * 3600000UL) { lastCheckMs = now; fetchBlocklist(updateUrl); }
  }
  if (!busy) delay(1);   // sleep only when idle: full speed under load, cool when quiet
}
