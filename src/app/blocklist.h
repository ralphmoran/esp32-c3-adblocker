// Hashing names and searching the blocklist in flash.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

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

static void clearCache() { memset(cacheState, 0, sizeof(cacheState)); }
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
  const uint32_t slot = h & (CACHE_SIZE - 1), key = (uint32_t)(h >> 8);
  if (cacheState[slot] && cacheKey[slot] == key) return cacheState[slot] == 2;
  const bool res = inFlash(h);
  cacheKey[slot] = key;
  cacheState[slot] = res ? 2 : 1;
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

// True when the set names this domain or a parent of it, mirroring how blocking matches.
static bool covers(const DomainSet& set, const char* domain) {
  if (!set.n) return false;                        // the usual case costs one compare
  for (const char* p = domain; p && *p;) {
    if (contains(set, fnv40(p, strlen(p)))) return true;
    const char* dot = strchr(p, '.'); p = dot ? dot + 1 : nullptr;
  }
  return false;
}
