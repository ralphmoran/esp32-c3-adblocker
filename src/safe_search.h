// Search engines and YouTube offer restricted addresses. Pure logic, unit-tested on the host.
#pragma once
#include <stdint.h>
#include <string.h>

struct SafeTarget {
  const char* name;      // the restricted address to send devices to
  uint32_t fallback;     // used until it has been looked up; network byte order, 0 = none
};
#define SAFE_IP(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
static const SafeTarget SAFE_TARGETS[] = {
  {"forcesafesearch.google.com", SAFE_IP(216, 239, 38, 120)},
  {"restrict.youtube.com",       SAFE_IP(216, 239, 38, 120)},
  {"strict.bing.com",            0},                          // its address changes
  {"safe.duckduckgo.com",        0},
};
enum { SAFE_GOOGLE, SAFE_YOUTUBE, SAFE_BING, SAFE_DUCK, SAFE_COUNT };

inline bool oneOf(const char* host, const char* const* list, int n) {
  for (int i = 0; i < n; i++) if (!strcmp(host, list[i])) return true;
  return false;
}
// google.com, google.de, google.co.uk, google.com.mx
inline bool isGoogleSearch(const char* host) {
  if (strncmp(host, "google.", 7)) return false;
  const char* tld = host + 7;
  if (!strcmp(tld, "com")) return true;
  if (!strncmp(tld, "co.", 3)) tld += 3;
  else if (!strncmp(tld, "com.", 4)) tld += 4;
  return strlen(tld) == 2 && !strchr(tld, '.');
}
// Which restricted address a lowercase host should get, or -1. A leading "www." is
// ignored, because the DNS parser has already removed it from what it passes in.
inline int safeTarget(const char* host) {
  static const char* const youtube[] = {"youtube.com", "m.youtube.com", "youtubei.googleapis.com",
                                        "youtube.googleapis.com", "youtube-nocookie.com"};
  static const char* const bing[] = {"bing.com"};
  static const char* const duck[] = {"duckduckgo.com", "html.duckduckgo.com", "lite.duckduckgo.com", "start.duckduckgo.com"};
  if (!strncmp(host, "www.", 4)) host += 4;
  if (oneOf(host, youtube, 5)) return SAFE_YOUTUBE;
  if (oneOf(host, bing, 1)) return SAFE_BING;
  if (oneOf(host, duck, 4)) return SAFE_DUCK;
  return isGoogleSearch(host) ? SAFE_GOOGLE : -1;
}

// The first IPv4 address in a reply whose question section is `questionLen` bytes, or 0.
inline uint32_t firstAddress(const uint8_t* msg, int len, int questionLen) {
  if (len < 12) return 0;
  int at = 12 + questionLen;
  for (int left = (msg[6] << 8) | msg[7]; left > 0; left--) {
    while (at < len && msg[at] && (msg[at] & 0xC0) != 0xC0) at += msg[at] + 1;   // skip the name
    at += at < len && (msg[at] & 0xC0) == 0xC0 ? 2 : 1;
    if (at + 10 > len) return 0;
    const int type = (msg[at] << 8) | msg[at + 1], size = (msg[at + 8] << 8) | msg[at + 9];
    at += 10;
    if (at + size > len) return 0;
    if (type == 1 && size == 4) return SAFE_IP(msg[at], msg[at + 1], msg[at + 2], msg[at + 3]);
    at += size;
  }
  return 0;
}
