// Pure DNS bookkeeping: no Arduino calls, so it is unit-tested on the host.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const uint32_t PENDING_TIMEOUT_MS = 3000;

// A standard query with one question. Replies must be ignored: answering them lets a
// forged packet bounce between two servers forever.
inline bool isPlainQuery(const uint8_t* pkt, int len) {
  return len >= 12 && (pkt[2] & 0xF8) == 0 && pkt[4] == 0 && pkt[5] == 1;
}

// Cuts a reply that did not fit down to header and question, flagged as truncated.
inline int truncateReply(uint8_t* reply, int questionLen) {
  reply[2] |= 0x02;
  memset(reply + 6, 0, 6);
  return 12 + questionLen;
}

// A small set of IPv4 addresses (the banned devices), kept even for devices not seen yet.
template <int N>
class IpList {
public:
  bool has(uint32_t ip) const { return find(ip) >= 0; }
  bool toggle(uint32_t ip) {                  // false: full, nothing changed
    const int i = find(ip);
    if (i >= 0) items[i] = items[--used];
    else if (used < N) items[used++] = ip;
    else return false;
    return true;
  }
  int size() const { return used; }
  uint32_t at(int i) const { return items[i]; }

private:
  int find(uint32_t ip) const {
    for (int i = 0; i < used; i++) if (items[i] == ip) return i;
    return -1;
  }
  uint32_t items[N] = {};
  int used = 0;
};

struct PendingQuery {
  bool active;
  uint16_t upstreamId, clientId, port, questionLen;
  uint32_t ip, when;
  uint64_t question;          // hash of the question section, so a reply must match it
};

// Queries sent upstream and not yet answered, so nobody waits for anybody else's reply.
// Fixed size: when full, the oldest is forgotten and that client simply retries.
template <int N>
class PendingTable {
public:
  void add(uint16_t upstreamId, uint16_t clientId, uint32_t ip, uint16_t port,
           const uint8_t* question, int len, uint32_t now) {
    int slot = 0;
    for (int i = 0; i < N; i++) {
      if (!slots[i].active) { slot = i; break; }
      if (now - slots[i].when > now - slots[slot].when) slot = i;
    }
    slots[slot] = {true, upstreamId, clientId, port, (uint16_t)len, ip, now, hash(question, len)};
  }

  // `reply` is a whole DNS message. Fills `out` and frees the slot when it answers one.
  bool take(const uint8_t* reply, int len, uint32_t now, PendingQuery& out) {
    if (len < 12) return false;
    const uint16_t id = (uint16_t)((reply[0] << 8) | reply[1]);
    for (int i = 0; i < N; i++) {
      PendingQuery& p = slots[i];
      if (!p.active || p.upstreamId != id || now - p.when > PENDING_TIMEOUT_MS) continue;
      if (len < 12 + p.questionLen || hash(reply + 12, p.questionLen) != p.question) continue;
      out = p; p.active = false;
      return true;
    }
    return false;
  }

private:
  static uint64_t hash(const uint8_t* b, int len) {   // FNV-1a
    uint64_t h = 0xcbf29ce484222325ULL;
    for (int i = 0; i < len; i++) { h ^= b[i]; h *= 0x100000001b3ULL; }
    return h;
  }
  PendingQuery slots[N] = {};
};
