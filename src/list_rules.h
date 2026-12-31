// Reading a saved domain list, one entry per line. No Arduino calls, so it is unit-tested.
// The text stays in flash; only the hashes are held in memory.
#pragma once
#include <stddef.h>
#include "domain_rules.h"

// Calls each(entry) for every non-empty line of `in` (anything whose read() returns a byte
// or -1). Stops and returns false as soon as each() does.
template <typename In, typename F> bool forEachEntry(In& in, F each) {
  char line[DOMAIN_MAX + 1];
  size_t n = 0;
  for (;;) {
    const int c = in.read();
    if (c >= 0 && c != '\n') {
      if (c != '\r' && n < DOMAIN_MAX) line[n++] = (char)c;
      continue;
    }
    line[n] = 0;
    if (n && !each((const char*)line)) return false;
    if (c < 0) return true;
    n = 0;
  }
}
