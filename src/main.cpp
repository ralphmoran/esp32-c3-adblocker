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
  #include "esp_netif.h"           // esp_netif_tcpip_exec
#include "backup_rules.h"
#include "auth.h"              // stored admin password + setup code (nothing compiled in)
#include "domain_rules.h"
#include "list_rules.h"      // domain/name validation + recent-blocked ring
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
// Overridable from build_flags (see platformio.ini).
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
WebServer web(80);
File blocklist;
uint32_t numHashes = 0, totalBlocked = 0, totalAllowed = 0;

static const int MAX_UDP_REPLY = 1460;   // longer replies are cut, and flagged as truncated
struct Stored { uint32_t ip; uint16_t port; uint8_t upstream; uint8_t data[MAX_UDP_REPLY + 1]; };
// The datagram the DNS task is working on; answers are built in place, so there is one copy.
static Stored current;
static uint8_t* const buf = current.data;

// first-level flash index (sorted sample hashes) + small direct-mapped cache
static uint8_t blIndex[INDEX_ENTRIES][HASH_BYTES];
static uint32_t cacheKey[CACHE_SIZE];     // the hash bits the slot number does not already give
static uint8_t cacheState[CACHE_SIZE];    // 0 empty, 1 allowed, 2 blocked
static_assert(HASH_BYTES <= 5 && CACHE_SIZE >= 256, "a cache key must fit 32 bits");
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

#ifndef MAX_PATTERNS
#define MAX_PATTERNS 16      // wildcard entries per list, 1 KB
#endif
struct DomainSet {           // user-managed domains: text in flash (one per line), hashes here
  const char* path;
  uint64_t hash[MAX_CUSTOM] = {}; int n = 0;
  PatternSet<MAX_PATTERNS> wild;   // the entries with a *, also counted in n
  explicit DomainSet(const char* file) : path(file) {}
};
DomainSet custom("/custom.txt");    // always blocked
DomainSet allowed("/allow.txt");    // never blocked (overrides every list)
#ifndef QUERY_LOG_SIZE
#define QUERY_LOG_SIZE 300   // about 112 bytes each, reserved at boot; shared fairly between devices
#endif
QueryLog<20> recentBlocked;           // kept apart so allowed traffic cannot push blocks out
QueryLog<QUERY_LOG_SIZE> queries;     // everything, for the Activity tab
static const int MAX_NAMES = 32;
struct DeviceName { uint8_t mac[6]; char name[NAME_MAX_LEN + 1]; };
DeviceName names[MAX_NAMES]; int numNames = 0;

BanList<32> banned;                   // devices refused all lookups, saved to /banned.txt
static MacSet<MAX_CLIENTS> known;     // devices the owner has seen, saved to /known.bin
static BonusList<8> bonusTime;        // bans lifted for a while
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
#include <mutex>
static std::mutex stateMutex;
struct StateGuard { std::lock_guard<std::mutex> held{stateMutex}; };

// 64-bit, unlike millis(), which wraps after 49 days and would fake a recent reboot.
static uint32_t uptimeSeconds() {
  return esp_timer_get_time() / 1000000LL;
}

// The firmware is one translation unit, split by subject. The order matters.
#include "app/blocklist.h"    // hashing names and searching the blocklist in flash
#include "app/storage.h"      // everything saved to flash, and the history behind the graphs
#include "app/network.h"      // the clock, the device table and the upstream resolver
#include "app/dns.h"          // answering lookups, in its own task
#include "app/login.h"        // escaping, and who may sign in
#include "app/dashboard.h"    // the JSON the dashboard reads
#include "app/actions.h"      // requests that change something
#include "app/updates.h"      // replacing the blocklist and the firmware
#include "app/backup.h"       // saving the settings to a file, and putting them back
#include "app/setup.h"        // the BOOT button, joining WiFi and the setup page
#include "app/routes.h"       // which address does what

void setup() {
  Serial.begin(115200); delay(300);
  Serial.println("\n[c3-adblock] booting");
  if (!LittleFS.begin(true)) Serial.println("LittleFS FAILED");
  reopenBlocklist();
  Serial.printf("blocklist: %u domains\n", numHashes);
  loadSet(custom); loadSet(allowed); loadNames(); loadBanned(); loadPolicy(); loadFilters(); loadKnown(); loadUpdateCfg(); upstreamLoad();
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
  registerRoutes();
  web.begin();
  if (hasAdminPassword()) {              // no password = no network flashing
    ArduinoOTA.setHostname("c3adblock");   // pio run -t upload --upload-port c3adblock.local
    ArduinoOTA.setPassword(adminPassword());
    ArduinoOTA.onError([](ota_error_t e) { if (e == OTA_AUTH_ERROR) lockouts.recordFailure(OTA_CLIENT, millis()); });
    ArduinoOTA.begin();
  }
  if (xTaskCreate(dnsTask, "dns", 8192, nullptr, 2, nullptr) != pdPASS) { Serial.println("DNS task FAILED"); ESP.restart(); }
  Serial.printf("DNS :53 + dashboard :80%s up\n", hasAdminPassword() ? " + OTA" : "");
}

void loop() {
  pollResetButton();
  sampleHistory();
  shiftActivity();
  if (updatesAllowed() && hasAdminPassword() && !lockouts.isLocked(OTA_CLIENT, millis())) ArduinoOTA.handle();
  web.handleClient();
  const bool busy = false;                 // DNS has its own task
  if (!blockingOn && resumeAt && (int32_t)(millis() - resumeAt) >= 0) { blockingOn = true; resumeAt = 0; }
  if (updateUrl.length()) {               // periodic remote blocklist auto-update
    uint32_t now = millis();
    if (lastCheckMs == 0) lastCheckMs = now;   // skip an immediate fetch on boot
    else if (now - lastCheckMs >= updateIntervalH * 3600000UL) { lastCheckMs = now; fetchBlocklist(updateUrl); }
  }
  if (!busy) delay(1);   // sleep only when idle: full speed under load, cool when quiet
}
