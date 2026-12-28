// Pure password rules: no Arduino calls, so they are unit-tested on the host
// (test/test_auth_rules, `pio test -e native`).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const size_t SECRET_MIN = 8;          // WPA2 minimum, reused for the admin password
static const size_t SECRET_MAX = 63;
static const size_t SETUP_CODE_LEN = 12;   // 12 chars of a 32-char alphabet = 60 bits

enum class PassError { None, TooShort, TooLong, Mismatch };

inline PassError checkNewPassword(const char* pass, const char* confirm) {
  const size_t n = strlen(pass);
  if (n < SECRET_MIN) return PassError::TooShort;
  if (n > SECRET_MAX) return PassError::TooLong;
  return strcmp(pass, confirm) ? PassError::Mismatch : PassError::None;
}

// Run time depends on the length of `given` only, never on how much of it matched.
inline bool samePassword(const char* given, const char* stored) {
  const size_t g = strlen(given), s = strlen(stored);
  uint8_t diff = g != s;
  for (size_t i = 0; i < g; i++) diff |= (uint8_t)given[i] ^ (uint8_t)stored[s ? i % s : 0];
  return diff == 0;
}

// The only Authorization scheme ever handed to the web library. The ESP32 core treats a
// bare header such as "admin" as a successful login for that user, without any password.
inline bool isBasicAuth(const char* header) { return strncmp(header, "Basic ", 6) == 0; }

// `random` holds SETUP_CODE_LEN random bytes; `out` needs SETUP_CODE_LEN + 1.
// The alphabet has exactly 32 symbols (no I, O, 0, 1), so `& 31` is unbiased.
inline void makeSetupCode(const uint8_t* random, char* out) {
  static const char ALPHABET[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for (size_t i = 0; i < SETUP_CODE_LEN; i++) out[i] = ALPHABET[random[i] & 31];
  out[SETUP_CODE_LEN] = 0;
}

// Brute-force brake without any delay(): the single loop also serves DNS.
// Five wrong passwords lock that client out for 30 s. All times are millis().
class LockoutTable {
public:
  bool isLocked(uint32_t ip, uint32_t now) {
    Slot* s = find(ip);
    if (s) return active(*s, now);
    return !spare(now);          // table full of locked clients: fail closed
  }

  void recordFailure(uint32_t ip, uint32_t now) {
    Slot* s = find(ip);
    if (!s) {
      s = spare(now);
      if (!s) return;
      *s = Slot{ip, 0, 0};
    }
    if (++s->fails >= MAX_FAILS) { s->fails = 0; s->until = now + LOCK_MS; if (!s->until) s->until = 1; }
  }

  void recordSuccess(uint32_t ip) { Slot* s = find(ip); if (s) *s = Slot{0, 0, 0}; }

private:
  static const int SLOTS = 8;
  static const uint8_t MAX_FAILS = 5;
  static const uint32_t LOCK_MS = 30000;
  struct Slot { uint32_t ip; uint32_t until; uint8_t fails; };   // until 0 = not locked
  Slot slots[SLOTS] = {};
  int next = 0;

  static bool active(const Slot& s, uint32_t now) { return s.until && (int32_t)(s.until - now) > 0; }
  Slot* find(uint32_t ip) {
    for (Slot& s : slots) if (s.ip == ip) return &s;
    return nullptr;
  }
  Slot* spare(uint32_t now) {    // round-robin over slots that are not currently locked
    for (int i = 0; i < SLOTS; i++) {
      Slot& s = slots[(next + i) % SLOTS];
      if (!active(s, now)) { next = (next + i + 1) % SLOTS; return &s; }
    }
    return nullptr;
  }
};
