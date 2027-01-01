// Requests that change something.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// Upstream shipped every state-changing/OTA endpoint with zero authentication —
// anyone on the LAN could reflash firmware or rewrite the blocklist. Gate them.
//
// Basic Auth alone isn't enough here: these are GET endpoints with side effects,
// and browsers auto-attach cached Basic Auth credentials to *any* request to an
// already-authenticated origin — including one triggered by a completely
// unrelated page the victim's browser visits later (e.g. <img src="http://
// c3adblock.local/forgetwifi">). That's CSRF, and it defeats the LAN-attacker
// threat model entirely: the attacker doesn't need network access, just to get
// the victim's browser to fire one request. A custom header can't be attached
// by a plain <img>/<form> CSRF vector (only same-origin fetch() can set it, and
// that's exactly what the dashboard's own JS does), so requiring one blocks the
// drive-by case without needing TLS, cookies, or a token endpoint.
static const char* CSRF_HEADER = "X-Requested-With";
static const char* CSRF_VALUE  = "c3-adblock";
static bool requireAuth() {                 // state changes: CSRF header + login
  if (web.header(CSRF_HEADER) != CSRF_VALUE) { web.send(403, "text/plain", "missing CSRF header"); return false; }
  return requireLogin();
}
static void replyDone(bool ok) { web.send(ok ? 200 : 400, "text/plain", ok ? "ok" : "rejected: invalid value or list full"); }
// Applies a change under the lock, then saves it.
template <typename F> static void changePolicy(F change) {
  bool ok;
  { StateGuard g; ok = change(); }
  replyDone(ok && savePolicy());
}
static void handleGroup() {                    // /group?name=Kids  or  /group?del=1
  if (!requireAuth()) return;
  if (web.hasArg("del")) {                     // the next group to take this number starts unfiltered
    const int id = web.arg("del").toInt();
    bool cleared;
    { StateGuard g; cleared = policy.exists(id) && filters.set(id, 0); }
    if (cleared) saveFilters();
  }
  changePolicy([] { return web.hasArg("del") ? policy.removeGroup(web.arg("del").toInt()) : policy.addGroup(web.arg("name").c_str()) != 0; });
}
static void handleFilter() {                   // /filter?g=1&f=3  (1 = safe search, 2 = family)
  if (!requireAuth()) return;
  bool ok;
  { StateGuard g; const int id = web.arg("g").toInt(); ok = policy.exists(id) && web.hasArg("f") && filters.set(id, web.arg("f").toInt()); }
  replyDone(ok && saveFilters());
}
static void handleAssign() {                   // /assign?mac=..&g=1  (g=0 leaves)
  if (!requireAuth()) return;
  changePolicy([] { uint8_t mac[6]; return parseMac(web.arg("mac").c_str(), mac) && policy.assign(mac, web.arg("g").toInt()); });
}
// A whole number from the request, no larger than max; absent means 0.
static bool argNumber(const char* name, uint32_t max, uint32_t* out) {
  const String v = web.arg(name);
  char* end = nullptr;
  *out = v.length() ? strtoul(v.c_str(), &end, 10) : 0;
  return !v.length() || (isdigit((unsigned char)v[0]) && !*end && *out <= max);
}
static bool addRuleFromRequest() {             // call with the state lock held
  uint32_t a, g, days, start, stop, from, until;
  if (!web.hasArg("a") || !argNumber("a", 2, &a) || !argNumber("g", EVERYONE, &g) || !argNumber("days", 127, &days) ||
      !argNumber("start", 1439, &start) || !argNumber("end", 1439, &stop) ||
      !argNumber("from", UINT32_MAX, &from) || !argNumber("until", UINT32_MAX, &until)) return false;
  uint8_t mac[6] = {};
  if (!g && !parseMac(web.arg("mac").c_str(), mac)) return false;
  const Clock now = clockNow();
  if (now.set) {
    if (until && until <= now.epoch) return false;
    policy.purge(now.epoch);
  }
  if (days && !timeZone.length()) return false;   // weekly hours would never apply
  const Schedule when = {(uint8_t)days, (uint16_t)start, (uint16_t)stop, from, until};
  return policy.addRule((Action)a, (int)g, mac, web.arg("d").c_str(), when);
}
static void handleRule() {                     // /rule?a=1&d=x.com&g=1&days=62&start=480&end=1080  or  /rule?del=7
  if (!requireAuth()) return;
  changePolicy([] { return web.hasArg("del") ? policy.removeRule(web.arg("del").toInt()) : addRuleFromRequest(); });
}
static void handleClear() {                    // /clear?list=block or allow: the list, and its device and group rules
  if (!requireAuth()) return;
  const String list = web.arg("list");
  if ((list != "block" && list != "allow") || !clearSet(list == "block" ? custom : allowed)) { replyDone(false); return; }
  changePolicy([] { policy.removeAll(web.arg("list") == "block" ? Action::Block : Action::Allow); return true; });
}
static void handleBonus() {                    // /bonus?mac=..&m=30   (m=0 ends it)
  if (!requireAuth()) return;
  uint8_t mac[6]; uint32_t minutes;
  bool ok = parseMac(web.arg("mac").c_str(), mac) && argNumber("m", 240, &minutes);
  if (ok) { StateGuard g; ok = bonusTime.grant(mac, uptimeSeconds(), minutes * 60); }
  replyDone(ok);
}
static void handleKnown() {                    // /known: every device listed now is expected
  if (!requireAuth()) return;
  { StateGuard g; for (int i = 0; i < numClients; i++) known.add(clients[i].mac); }
  replyDone(saveKnown());
}
static void handleListed() {                   // /listed?d=x.com: is it in the downloaded blocklist?
  if (!requireLogin()) return;
  char d[DOMAIN_MAX + 1];
  if (!normalizeDomain(web.arg("d").c_str(), d)) { replyDone(false); return; }
  bool hit;
  { StateGuard g; hit = numHashes && isBlocked(d); }     // the DNS task shares the search buffers
  web.send(200, "text/plain", hit ? "1" : "0");
}
static void handleBrowserTime() {              // /time?t=epoch; only while no server has answered
  if (!requireAuth()) return;
  uint32_t t;
  bool ok = argNumber("t", UINT32_MAX, &t) && t > 1700000000;
  if (ok && time(nullptr) <= 1700000000) {
    const struct timeval tv = {(time_t)t, 0};
    ok = settimeofday(&tv, nullptr) == 0;
  }
  replyDone(ok);
}
static void handleTimeZone() {                 // /timezone?tz=PST8PDT,M3.2.0,M11.1.0
  if (!requireAuth()) return;
  const String z = web.arg("tz");
  if (!validZone(z.c_str())) { replyDone(false); return; }
  { StateGuard g; timeZone = z; applyZone(); }
  replyDone(replaceFile("/tz.txt", [&](File& f) { return f.print(z) == z.length(); }));
}
static void handleBan() {
  if (!requireAuth()) return;
  IPAddress ip;
  bool ok = ip.fromString(web.arg("ip"));
  if (ok) { StateGuard g; ok = banned.toggle(getClient((uint32_t)ip)->mac, (uint32_t)ip); }
  if (ok) saveBanned();
  replyDone(ok);
}
