// Everything saved to flash, and the history behind the graphs.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// ---------- persistence ----------
// Writes beside the file and renames over it, so a power cut keeps the old one.
template <typename F> static bool replaceFile(const char* path, F write) {
  const String next = String(path) + ".new";
  File f = LittleFS.open(next, "w"); if (!f) return false;
  const bool whole = write(f);
  f.close();
  return whole && LittleFS.rename(next, path);
}
static bool writeBytes(File& f, const void* data, size_t n) { return f.write((const uint8_t*)data, n) == n; }
// Copies the saved list without `skip`, then appends `extra`. Either may be null.
static bool rewriteList(const DomainSet& set, const char* skip, const char* extra) {
  return replaceFile(set.path, [&](File& f) {
    if (set.n) {
      File old = LittleFS.open(set.path, "r");
      if (!old || !forEachEntry(old, [&](const char* d) { return (skip && !strcmp(d, skip)) || f.println(d) >= strlen(d); }))
        return false;
    }
    return !extra || f.println(extra) >= strlen(extra);
  });
}
static int indexIn(const DomainSet& set, uint64_t h) {
  for (int i = 0; i < set.n; i++) if (set.hash[i] == h) return i;
  return -1;
}
static bool removeDomain(DomainSet& set, const String& raw) {
  char d[DOMAIN_MAX + 1];
  if (!normalizeEntry(raw.c_str(), d)) return false;
  int i = indexIn(set, fnv40(d, strlen(d)));
  if (i < 0 || !rewriteList(set, d, nullptr)) return false;
  StateGuard g;
  set.hash[i] = set.hash[--set.n];
  if (isPattern(d)) set.wild.remove(d);
  return true;
}
static bool roomFor(const DomainSet& set, const char* d) { return set.n < MAX_CUSTOM && !(isPattern(d) && set.wild.full()); }
static void rememberDomain(DomainSet& set, const char* d) {     // RAM only
  const uint64_t h = fnv40(d, strlen(d));
  if (!roomFor(set, d) || indexIn(set, h) >= 0) return;
  StateGuard g;
  if (isPattern(d) && !set.wild.add(d)) return;
  set.hash[set.n++] = h;
}
static bool addDomain(DomainSet& set, const String& raw) {
  char d[DOMAIN_MAX + 1];
  if (!normalizeEntry(raw.c_str(), d)) return false;
  if (indexIn(set, fnv40(d, strlen(d))) >= 0) return true;
  if (!roomFor(set, d) || !rewriteList(set, nullptr, d)) return false;
  rememberDomain(set, d);
  return true;
}
static bool clearSet(DomainSet& set) {
  if (!replaceFile(set.path, [](File&) { return true; })) return false;
  StateGuard g;
  set.n = 0;
  set.wild.clear();
  return true;
}
static void loadSet(DomainSet& set) {
  set.n = 0; set.wild.clear(); File f = LittleFS.open(set.path, "r"); if (!f) return;
  forEachEntry(f, [&](const char* line) {
    char d[DOMAIN_MAX + 1];
    if (normalizeEntry(line, d)) rememberDomain(set, d);
    return true;
  });
  f.close();
}

// ---------- device names (by MAC, so they survive IP changes) ----------
static int nameIndex(const uint8_t* mac) {
  for (int i = 0; i < numNames; i++) if (!memcmp(names[i].mac, mac, 6)) return i;
  return -1;
}
static void saveNames() {
  replaceFile("/names.bin", [](File& f) { return writeBytes(f, names, numNames * sizeof(DeviceName)); });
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
  replaceFile("/banned.txt", [](File& f) {
    for (int i = 0; i < banned.size(); i++) {
      const Ban& b = banned.at(i);
      String line = IPAddress(b.ip).toString();
      if (macKnown(b.mac)) line += " " + macStr(b.mac);
      if (f.println(line) < line.length()) return false;
    }
    return true;
  });
}

// ---------- devices already seen ----------
static void loadKnown() {
  File f = LittleFS.open("/known.bin", "r"); if (!f) return;
  uint8_t mac[6];
  while (f.read(mac, 6) == 6) known.add(mac);
  f.close();
}
static bool saveKnown() {                      // web side only
  return replaceFile("/known.bin", [](File& f) { return writeBytes(f, known.mac, 6 * known.n); });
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
static bool savePolicy() {                     // web side only
  return replaceFile(POLICY_PATH, [](File& f) { return writeBytes(f, &policy, sizeof(policy)); });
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
  return replaceFile("/filters.bin", [](File& f) { return writeBytes(f, &filters, sizeof(filters)); });
}
