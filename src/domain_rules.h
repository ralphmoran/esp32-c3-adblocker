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

// The last N distinct (domain, device, result) lookups, in RAM only: no flash wear,
// nothing kept after a reboot. The size is fixed at compile time, so logging can never
// run the board out of memory. When full, the device holding the most entries gives up its
// oldest, so a chatty device cannot erase a quiet one's history.
template <int N>
class QueryLog {
public:
  struct Entry { char domain[DOMAIN_MAX + 1]; bool blocked; uint16_t count; uint32_t ip, when; };

  void add(const char* raw, uint32_t ip, bool blocked, uint32_t now) {
    char d[DOMAIN_MAX + 1];
    if (!normalizeDomain(raw, d)) return;
    int slot = -1;
    for (int i = 0; i < used && slot < 0; i++)
      if (entries[i].ip == ip && entries[i].blocked == blocked && !strcmp(entries[i].domain, d)) slot = i;
    if (slot < 0) {
      if (used < N) slot = used++;
      else slot = victim(now);
      memcpy(entries[slot].domain, d, sizeof(d));
      entries[slot].blocked = blocked; entries[slot].ip = ip; entries[slot].count = 0;
    }
    entries[slot].when = now;
    if (entries[slot].count < UINT16_MAX) entries[slot].count++;   // stops there, never wraps to 0
  }
  int size() const { return used; }
  const Entry& at(int i) const { return entries[i]; }
  void move(uint32_t from, uint32_t to) {      // a device changed address
    for (int i = 0; i < used; i++) if (entries[i].ip == from) entries[i].ip = to;
  }

private:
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
