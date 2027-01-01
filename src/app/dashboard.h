// The JSON the dashboard reads.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// Domains in a log entry passed normalizeDomain(), so they need no JSON escaping.
template <typename E>
static String entryJson(const E& e) {
  return String("{\"d\":\"") + e.domain + "\",\"ip\":\"" + IPAddress(e.ip).toString() + "\",\"b\":" + (isRefused(e.outcome) ? 1 : 0) + ",\"w\":" + (int)e.outcome +
         ",\"n\":" + e.count + ",\"ago\":" + (millis() - e.when) / 1000 + "}";
}
// Replies go out in pieces of about 1 KB, so no big string is ever built on the heap.
// What the DNS task also writes is copied under the lock; formatting and sending are not.
// Everything else is written only by the web side, which is what is running here.
struct Chunked {
  String buf;
  void begin(const char* first) {
    web.setContentLength(CONTENT_LENGTH_UNKNOWN);
    web.send(200, "application/json", "");
    buf = first;
  }
  void add(const String& s) {
    buf += s;
    if (buf.length() >= 1024) { web.sendContent(buf); buf = ""; }
  }
  void end() {
    if (buf.length()) web.sendContent(buf);
    web.sendContent("");
    buf = "";
  }
  template <typename F> void array(F item) {   // item(i, out) returns false past the end
    for (int i = 0;; i++) {
      String s;
      if (!item(i, s)) break;
      add(i ? "," + s : s);
    }
  }
  // For data the DNS task changes: copy(i, value) runs locked, format(value) does not.
  template <typename T, typename Copy, typename Format> void shared(Copy copy, Format format) {
    for (int i = 0;; i++) {
      T value;
      { StateGuard g; if (!copy(i, value)) break; }
      const String s = format(value);
      add(i ? "," + s : s);
    }
  }
};
template <int N> static void logArray(Chunked& out, const QueryLog<N>& log) {
  typedef typename QueryLog<N>::Entry Entry;
  out.shared<Entry>([&](int i, Entry& e) { if (i >= log.size()) return false; e = log.at(i); return true; },
                    [](const Entry& e) { return entryJson(e); });
}
static void handleQueries() {
  if (!requireLogin()) return;
  Chunked out;
  out.begin("[");
  logArray(out, queries);
  out.add("]");
  out.end();
}
static void listArray(Chunked& out, const DomainSet& set) {   // read from flash, no lock: web side writes
  if (!set.n) return;
  File f = LittleFS.open(set.path, "r"); if (!f) return;
  bool first = true;
  forEachEntry(f, [&](const char* d) {
    String item = first ? "\"" : ",\"";
    item += jesc(d); item += '"';
    out.add(item);
    first = false;
    return true;
  });
}
static bool copyClient(int i, Dev& out) {
  if (i >= numClients) return false;
  out = clients[i];
  return true;
}
static String clientJson(const Dev& c) {
  const int n = nameIndex(c.mac);
  return "{\"ip\":\"" + IPAddress(c.ip).toString() + "\",\"name\":\"" + (n >= 0 ? jesc(names[n].name) : String()) +
      "\",\"mac\":\"" + macStr(c.mac) + "\",\"blocked\":" + c.blocked + ",\"allowed\":" + c.allowed +
      ",\"bonus\":" + bonusTime.left(c.mac, uptimeSeconds()) +
      ",\"new\":" + (macKnown(c.mac) && n < 0 && !policy.groupOf(c.mac) && !known.has(c.mac) ? "true" : "false") +
      ",\"banned\":" + (banned.has(c.mac, c.ip) ? "true" : "false") + ",\"group\":" + policy.groupOf(c.mac) + ",\"ruled\":" + (policy.banned(c.mac, clockNow()) ? "true" : "false") + "}";
}
static String groupsJson() {                   // at most GROUP_MAX short entries
  String j;
  for (int id = 1; id <= GROUP_MAX; id++)
    if (policy.exists(id)) j += String(j.length() ? "," : "") + "{\"id\":" + id + ",\"filter\":" + filters.get(id) + ",\"name\":\"" + jesc(policy.groupName(id)) + "\"}";
  return j;
}
static bool ruleItem(int i, String& s) {
  if (i >= policy.ruleCount()) return false;
  const Rule& r = policy.ruleAt(i);
  const Schedule& w = r.when;
  s = String("{\"id\":") + r.id + ",\"a\":" + (int)r.action + ",\"g\":" + r.group + ",\"mac\":\"" + (r.group ? String() : macStr(r.mac)) +
      "\",\"d\":\"" + jesc(r.domain) + "\",\"days\":" + w.days + ",\"start\":" + w.start + ",\"end\":" + w.end +
      ",\"from\":" + w.from + ",\"until\":" + w.until +
      ",\"on\":" + (w.covers(clockNow(), r.action != Action::Allow) ? "true" : "false") + "}";
  return true;
}
static String clockJson() {
  const Clock c = clockNow();
  static const char* const DAY[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  char now[12] = "";
  if (c.set && c.local) snprintf(now, sizeof(now), "%s %02u:%02u", DAY[c.day], c.minute / 60, c.minute % 60);
  return String("\"clock\":\"") + now + "\",\"clockSet\":" + (c.set ? "true" : "false") + ",\"tz\":\"" + jesc(timeZone.c_str()) + "\"";
}
static bool historyItem(int i, String& s) {
  if (i >= history.size()) return false;
  const Sample& h = history.at(i);
  s = String("[") + h.blocked + "," + h.allowed + "]";
  return true;
}
static void handleHistory() {                  // /history.json, oldest sample first
  if (!requireLogin()) return;
  const String head = String("{\"step\":") + HISTORY_STEP_S + ",\"age\":" + (millis() - sampledAtMs) / 1000 + ",\"points\":[";
  Chunked out;
  out.begin(head.c_str());
  out.array(historyItem);
  out.add("]}");
  out.end();
}
static String activityJson(const Dev& c) {
  String s = "{\"ip\":\"" + IPAddress(c.ip).toString() + "\",\"n\":[";
  for (int b = 0; b < ACTIVITY_LEN; b++) { if (b) s += ','; s += c.activity.n[b]; }
  return s + "]}";
}
static void handleActivity() {                 // /activity.json: lookups per device over time
  if (!requireLogin()) return;
  const String head = String("{\"step\":") + ACTIVITY_STEP_S + ",\"devices\":[";
  Chunked out;
  out.begin(head.c_str());
  out.shared<Dev>(copyClient, activityJson);
  out.add("]}");
  out.end();
}
static void shiftActivity() {                  // called from loop()
  // Columns follow clock hours once the time is known, hours since start until then.
  static uint32_t hour = 0;
  static bool byClock = false;
  const time_t t = time(nullptr);
  const bool set = t > 1700000000;
  const uint32_t now = (set ? (uint32_t)t : millis() / 1000) / ACTIVITY_STEP_S;
  if (set != byClock) { byClock = set; hour = now; }   // the time just arrived: keep the counts
  if (now == hour) return;
  hour = now;
  StateGuard g;
  for (int i = 0; i < numClients; i++) clients[i].activity.shift();
}
static const uint32_t TOTAL_RAM = 327680;
static uint32_t lowestHeap() { return ESP.getMinFreeHeap(); }
// Called from loop(): records what happened since the previous sample.
static void sampleHistory() {
  static uint32_t lastBlocked = 0, lastAllowed = 0;
  if (millis() - sampledAtMs < HISTORY_STEP_S * 1000UL) return;
  sampledAtMs = millis();
  StateGuard g;
  history.add(totalBlocked - lastBlocked, totalAllowed > lastAllowed ? totalAllowed - lastAllowed : 0);
  lastBlocked = totalBlocked; lastAllowed = totalAllowed;
}
static const char* restartReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power on";
    case ESP_RST_SW:       return "restart (update or settings)";
    case ESP_RST_PANIC:    return "crash";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "froze, then restarted itself";
    case ESP_RST_BROWNOUT: return "weak power supply";
    case ESP_RST_USB:      return "USB (flashing or logs)";
    default:               return "other";
  }
}
static String healthJson() {
  Health h;
  { StateGuard g; h = health; }
  const uint32_t pendingNow = millis() - h.sentAt < PENDING_TIMEOUT_MS ? h.waiting : 0;
  const uint32_t lost = h.asked > h.answered + pendingNow ? h.asked - h.answered - pendingNow : 0;
  // Three or more sent, none answered within the time allowed: the resolver is unreachable.
  const bool down = h.unheard >= 3 && millis() - h.unheardAt > PENDING_TIMEOUT_MS;
  return String("\"health\":{\"asked\":") + h.asked + ",\"lost\":" + lost + ",\"replyMs\":" + h.times.median() +
         ",\"down\":" + (down ? "true" : "false") + ",\"restart\":\"" + restartReason() + "\"}";
}
static void handleStats() {
  if (!requireLogin()) return;
  learnMacs();
  const uint32_t up = uptimeSeconds();
  char ut[24]; snprintf(ut, sizeof(ut), "%lud %luh %lum", (unsigned long)(up/86400), (unsigned long)((up%86400)/3600), (unsigned long)((up%3600)/60));
  uint32_t blockedTotal, allowedTotal;
  int busiest;
  { StateGuard g; blockedTotal = totalBlocked; allowedTotal = totalAllowed; busiest = peakWaiting; }
  const String head = "{\"ip\":\"" + WiFi.localIP().toString() + "\",\"blocked\":" + blockedTotal + ",\"allowed\":" + allowedTotal +
           ",\"domains\":" + numHashes + ",\"rssi\":" + WiFi.RSSI() + ",\"ap\":\"" + WiFi.BSSIDstr() + "\",\"channel\":" + WiFi.channel() + ",\"temp\":" + String(temperatureRead(), 1) +
           ",\"heap\":" + ESP.getFreeHeap() + ",\"minHeap\":" + lowestHeap() + ",\"totalRam\":" + TOTAL_RAM + ",\"maxDevices\":" + MAX_CLIENTS + ",\"peakWaiting\":" + busiest + ",\"maxWaiting\":" + MAX_PENDING + ",\"uptime\":\"" + ut + "\",\"up\":" + up +
           ",\"dns\":\"" + upstreamDns.toString() + "\",\"dnsSource\":\"" + upstreamSource + "\"" +
           ",\"upurl\":\"" + jesc(updateUrl) + "\",\"upiv\":" + updateIntervalH + ",\"upstat\":\"" + jesc(updateStatus) + "\"" +
           ",\"blocking\":" + (blockingOn ? "true" : "false") +
           ",\"resumeIn\":" + (uint32_t)(!blockingOn && resumeAt ? (resumeAt - millis()) / 1000 : 0) +
           ",\"clients\":[";
  Chunked out;
  out.begin(head.c_str());
  out.shared<Dev>(copyClient, clientJson);
  String groups;
  String clockPart;
  groups = groupsJson();
  clockPart = clockJson();
  out.add("]," + healthJson() + "," + clockPart + ",\"groups\":[" + groups + "],\"rules\":[");
  out.array(ruleItem);
  out.add("],\"custom\":[");
  listArray(out, custom);
  out.add("],\"allow\":[");
  listArray(out, allowed);
  out.add("],\"recent\":[");
  logArray(out, recentBlocked);
  out.add("]}");
  out.end();
}
