// Pure DNS bookkeeping: no Arduino calls, so it is unit-tested on the host.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>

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

// True when a reply holds the address 0.0.0.0 or ::, how a filtering resolver says no.
inline bool isNullAnswer(const uint8_t* msg, int len, int questionLen) {
  if (len < 12) return false;
  int at = 12 + questionLen;
  for (int left = (msg[6] << 8) | msg[7]; left > 0; left--) {
    while (at < len && msg[at] && (msg[at] & 0xC0) != 0xC0) at += msg[at] + 1;   // skip the name
    at += at < len && (msg[at] & 0xC0) == 0xC0 ? 2 : 1;
    if (at + 10 > len) return false;
    const int type = (msg[at] << 8) | msg[at + 1], size = (msg[at + 8] << 8) | msg[at + 9];
    at += 10;
    if (at + size > len) return false;
    if ((type == 1 && size == 4) || (type == 28 && size == 16)) {
      int i = 0;
      while (i < size && !msg[at + i]) i++;
      if (i == size) return true;
    }
    at += size;
  }
  return false;
}

// The banned devices, kept even while they are away. A ban follows the hardware address;
// the IP is only used when a MAC is unknown (not learned yet).
struct Ban { uint8_t mac[6]; uint32_t ip; };
inline bool macKnown(const uint8_t* m) { return (m[0] | m[1] | m[2] | m[3] | m[4] | m[5]) != 0; }

template <int N>
class BanList {
public:
  bool has(const uint8_t* mac, uint32_t ip) const { return find(mac, ip) >= 0; }
  bool toggle(const uint8_t* mac, uint32_t ip) {   // false: full, nothing changed
    int i = find(mac, ip);
    if (i < 0) return add(mac, ip);
    for (; i >= 0; i = find(mac, ip)) items[i] = items[--used];
    return true;
  }
  bool add(const uint8_t* mac, uint32_t ip) {
    if (used >= N) return false;
    memcpy(items[used].mac, mac, 6); items[used++].ip = ip;
    return true;
  }
  int size() const { return used; }
  const Ban& at(int i) const { return items[i]; }

private:
  int find(const uint8_t* mac, uint32_t ip) const {
    for (int i = 0; i < used; i++)
      if (macKnown(mac) && macKnown(items[i].mac) ? !memcmp(items[i].mac, mac, 6) : items[i].ip == ip) return i;
    return -1;
  }
  Ban items[N] = {};
  int used = 0;
};

// Devices already seen and accepted, by MAC. When full, the oldest is forgotten.
template <int N>
struct MacSet {
  uint8_t mac[N][6] = {};
  int n = 0;
  bool has(const uint8_t* m) const {
    for (int i = 0; i < n; i++) if (!memcmp(mac[i], m, 6)) return true;
    return false;
  }
  void add(const uint8_t* m) {
    if (!macKnown(m) || has(m)) return;
    if (n == N) { memmove(mac[0], mac[1], 6 * (N - 1)); n--; }
    memcpy(mac[n++], m, 6);
  }
};

// Devices whose bans are lifted for a while. RAM only: a restart brings the bans back.
template <int N>
class BonusList {
public:
  // 0 seconds ends it. False: unknown device, or every place is in use.
  bool grant(const uint8_t* mac, uint32_t now, uint32_t seconds) {
    int slot = -1;
    for (int i = 0; i < N; i++) {
      if (!memcmp(item[i].mac, mac, 6)) { slot = i; break; }
      if (slot < 0 && item[i].until <= now) slot = i;
    }
    if (!macKnown(mac) || slot < 0) return false;
    memcpy(item[slot].mac, mac, 6);
    item[slot].until = now + seconds;
    return true;
  }
  uint32_t left(const uint8_t* mac, uint32_t now) const {
    for (int i = 0; i < N; i++)
      if (item[i].until > now && !memcmp(item[i].mac, mac, 6)) return item[i].until - now;
    return 0;
  }

private:
  struct Item { uint8_t mac[6]; uint32_t until; } item[N] = {};
};

// The last reply times. Their middle value ignores the odd slow lookup, which an average does not.
struct ReplyTimes {
  static const int N = 15;
  uint16_t ms[N];
  uint8_t count, next;
  void add(uint32_t took) {
    ms[next] = took > 0xFFFF ? 0xFFFF : (uint16_t)took;
    next = (next + 1) % N;
    if (count < N) count++;
  }
  uint32_t median() const {                    // 0 = nothing answered yet
    if (!count) return 0;
    uint16_t sorted[N];
    memcpy(sorted, ms, sizeof(ms));
    std::nth_element(sorted, sorted + count / 2, sorted + count);
    return sorted[count / 2];
  }
};

struct PendingQuery {
  bool active;
  uint16_t upstreamId, clientId, port, questionLen;
  uint32_t ip, when, server;  // server: the resolver asked, the only one allowed to answer
  uint64_t question;          // hash of the question section, so a reply must match it
};

// Queries sent upstream and not yet answered, so nobody waits for anybody else's reply.
// Fixed size: when full, the oldest is forgotten and that client simply retries.
template <int N>
class PendingTable {
public:
  void add(uint16_t upstreamId, uint16_t clientId, uint32_t ip, uint16_t port,
           const uint8_t* question, int len, uint32_t now, uint32_t server) {
    int slot = 0;
    for (int i = 0; i < N; i++) {
      if (!slots[i].active) { slot = i; break; }
      if (now - slots[i].when > now - slots[slot].when) slot = i;
    }
    slots[slot] = {true, upstreamId, clientId, port, (uint16_t)len, ip, now, server, hash(question, len)};
  }

  // How many lookups are still waiting for the resolver.
  int waiting(uint32_t now) const {
    int n = 0;
    for (int i = 0; i < N; i++) n += slots[i].active && now - slots[i].when <= PENDING_TIMEOUT_MS;
    return n;
  }

  // `reply` is a whole DNS message. Fills `out` and frees the slot when it answers one.
  bool take(const uint8_t* reply, int len, uint32_t now, uint32_t server, PendingQuery& out) {
    if (len < 12) return false;
    const uint16_t id = (uint16_t)((reply[0] << 8) | reply[1]);
    for (int i = 0; i < N; i++) {
      PendingQuery& p = slots[i];
      if (!p.active || p.upstreamId != id || p.server != server || now - p.when > PENDING_TIMEOUT_MS) continue;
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
