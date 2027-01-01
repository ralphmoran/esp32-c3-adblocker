// Pure domain/name handling: no Arduino calls, so it is unit-tested on the host.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const size_t DOMAIN_MAX = 100;
static const size_t NAME_MAX_LEN = 24;

// Trims, lowercases, drops "*.", "www." and a trailing dot (every entry covers subdomains). Accepts only [a-z0-9._-] with
// a dot, so a stored name can never break the list files or the stats JSON.
inline bool normalizeDomain(const char* in, char* out) {   // out: DOMAIN_MAX + 1
  while (*in == ' ') in++;
  if (in[0] == '*' && in[1] == '.') in += 2;
  size_t n = strlen(in);
  while (n && (in[n - 1] == ' ' || in[n - 1] == '.')) n--;
  if (n > 4 && (in[0] | 32) == 'w' && (in[1] | 32) == 'w' && (in[2] | 32) == 'w' && in[3] == '.') { in += 4; n -= 4; }
  if (!n || n > DOMAIN_MAX) return false;
  bool dot = false;
  for (size_t i = 0; i < n; i++) {
    char c = in[i];
    if (c >= 'A' && c <= 'Z') c += 32;
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_')) return false;
    dot |= c == '.';
    out[i] = c;
  }
  out[n] = 0;
  return dot;
}

// An entry with a * is a wildcard pattern, matched against the whole name.
static const size_t PATTERN_MAX_LEN = 63;
inline bool isPattern(const char* entry) { return strchr(entry, '*') != nullptr; }

// No recursion, and at worst pattern length times name length.
inline bool globMatch(const char* pattern, const char* text) {
  const char* star = nullptr;
  const char* retry = nullptr;
  while (*text) {
    if (*pattern == '*') { star = ++pattern; retry = text; }
    else if (*pattern == *text) { pattern++; text++; }
    else if (star) { pattern = star; text = ++retry; }
    else return false;
  }
  while (*pattern == '*') pattern++;
  return !*pattern;
}

// A plain entry covers its subdomains; a pattern must match the whole name.
inline bool matches(const char* entry, const char* domain) {
  if (isPattern(entry)) return globMatch(entry, domain);
  const size_t e = strlen(entry), d = strlen(domain);
  return d >= e && !strcmp(domain + d - e, entry) && (d == e || domain[d - e - 1] == '.');
}

// What may be put on a list or in a rule: a domain, or a pattern that is not too broad.
inline bool normalizeEntry(const char* in, char* out) {    // out: DOMAIN_MAX + 1
  while (*in == ' ') in++;
  if (!isPattern(in[0] == '*' && in[1] == '.' ? in + 2 : in)) return normalizeDomain(in, out);
  size_t n = strlen(in);
  while (n && (in[n - 1] == ' ' || in[n - 1] == '.')) n--;
  if (n > PATTERN_MAX_LEN) return false;
  size_t literal = 0;
  for (size_t i = 0; i < n; i++) {
    char c = in[i];
    if (c >= 'A' && c <= 'Z') c += 32;
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_' || c == '*')) return false;
    literal += c != '*' && c != '.';
    out[i] = c;
  }
  out[n] = 0;
  return literal >= 3 && !globMatch(out, "a.com") && !globMatch(out, "a.net") && !globMatch(out, "a.org");
}

// A list's patterns, held as text: a hash cannot match a wildcard.
template <int N>
struct PatternSet {
  char text[N][PATTERN_MAX_LEN + 1] = {};
  int n = 0;
  bool full() const { return n >= N; }
  bool add(const char* pattern) {
    if (full() || strlen(pattern) > PATTERN_MAX_LEN) return false;
    strcpy(text[n++], pattern);
    return true;
  }
  void remove(const char* pattern) {
    for (int i = 0; i < n; i++)
      if (!strcmp(text[i], pattern)) { if (i != --n) strcpy(text[i], text[n]); return; }
  }
  void clear() { n = 0; }
  bool matches(const char* domain) const {
    for (int i = 0; i < n; i++) if (globMatch(text[i], domain)) return true;
    return false;
  }
};

// Keeps printable ASCII only, trimmed, at most NAME_MAX_LEN characters.
inline void cleanName(const char* in, char* out) {          // out: NAME_MAX_LEN + 1
  size_t n = 0;
  for (; *in && n < NAME_MAX_LEN; in++)
    if (*in >= 32 && *in < 127 && (n || *in != ' ')) out[n++] = *in;
  while (n && out[n - 1] == ' ') n--;
  out[n] = 0;
}

// "aa:bb:cc:dd:ee:ff" only. Hand-rolled: sscanf would cost kilobytes of flash.
// All zeros means "unknown MAC", so it is rejected too.
inline bool parseMac(const char* s, uint8_t* mac) {
  if (strlen(s) != 17) return false;
  uint8_t any = 0;
  for (int i = 0; i < 17; i++) {
    const char c = s[i];
    if (i % 3 == 2) { if (c != ':') return false; continue; }
    int v;
    if (c >= '0' && c <= '9') v = c - '0';
    else if ((c | 32) >= 'a' && (c | 32) <= 'f') v = (c | 32) - 'a' + 10;
    else return false;
    mac[i / 3] = (i % 3) ? (uint8_t)(mac[i / 3] | v) : (uint8_t)(v << 4);
    any |= v;
  }
  return any != 0;
}

// What happened to a lookup, and why. The dashboard lists these in the same order;
// everything from FamilyBlocked on means the device was refused.
enum class Outcome : uint8_t {
  Allowed, Paused, OnAllowList, AllowedByRule, FamilyChecked, SafeSearch,
  FamilyBlocked, ListBlocked, OwnListBlocked, RuleBlocked, Banned
};
inline bool isRefused(Outcome o) { return o >= Outcome::FamilyBlocked; }

// The last N distinct (domain, device) lookups, in RAM only: no flash wear,
// nothing kept after a reboot. The size is fixed at compile time, so logging can never
// run the board out of memory. When full, the device holding the most entries gives up its
// oldest, so a chatty device cannot erase a quiet one's history.
template <int N>
class QueryLog {
public:
  struct Entry { char domain[DOMAIN_MAX + 1]; Outcome outcome; uint16_t count; uint32_t ip, when; };

  // One row per domain and device, showing what happened to its latest lookup.
  void add(const char* raw, uint32_t ip, Outcome outcome, uint32_t now) {
    char d[DOMAIN_MAX + 1];
    if (!normalizeDomain(raw, d)) return;
    int slot = find(d, ip);
    if (slot < 0) {
      if (used < N) slot = used++;
      else slot = victim(now);
      memcpy(entries[slot].domain, d, sizeof(d));
      entries[slot].ip = ip; entries[slot].count = 0; entries[slot].outcome = outcome;
    }
    // A filtered name stays filtered while it is still being sent to the family resolver.
    if (!(entries[slot].outcome == Outcome::FamilyBlocked && outcome == Outcome::FamilyChecked)) entries[slot].outcome = outcome;
    entries[slot].when = now;
    if (entries[slot].count < UINT16_MAX) entries[slot].count++;   // stops there, never wraps to 0
  }
  // The family resolver refused a name it was asked about.
  void filtered(const char* raw, uint32_t ip) {
    char d[DOMAIN_MAX + 1];
    const int slot = normalizeDomain(raw, d) ? find(d, ip) : -1;
    if (slot >= 0) entries[slot].outcome = Outcome::FamilyBlocked;
  }
  int size() const { return used; }
  const Entry& at(int i) const { return entries[i]; }
  void move(uint32_t from, uint32_t to) {      // a device changed address
    for (int i = 0; i < used; i++) if (entries[i].ip == from) entries[i].ip = to;
  }

private:
  int find(const char* d, uint32_t ip) const {
    for (int i = 0; i < used; i++)
      if (entries[i].ip == ip && !strcmp(entries[i].domain, d)) return i;
    return -1;
  }
  // Oldest entry of the biggest holder; between equals, the older one. One pass per device.
  int victim(uint32_t now) const {
    uint8_t counted[(N + 7) / 8] = {};
    int best = 0, bestCount = 0;
    for (int i = 0; i < N; i++) {
      if (counted[i / 8] & (1 << (i % 8))) continue;
      int count = 0, oldest = i;
      for (int j = i; j < N; j++) {
        if (entries[j].ip != entries[i].ip) continue;
        counted[j / 8] |= 1 << (j % 8);
        count++;
        if (now - entries[j].when > now - entries[oldest].when) oldest = j;
      }
      if (count > bestCount || (count == bestCount && now - entries[oldest].when > now - entries[best].when)) {
        best = oldest; bestCount = count;
      }
    }
    return best;
  }
  Entry entries[N] = {};
  int used = 0;
};
