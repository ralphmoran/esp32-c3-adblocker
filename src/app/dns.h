// Answering lookups, in its own task.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// ---------- DNS ----------
static size_t parseQuery(const uint8_t* pkt, int len, char* out, uint16_t* qtype, int* qend) {
  if (len < 13) return 0; int i = 12; size_t o = 0;
  while (i < len) { uint8_t l = pkt[i++]; if (l == 0) break; if (l & 0xC0) return 0;
    if (o + l + 1 >= 250 || i + l > len) return 0; if (o) out[o++] = '.';
    for (uint8_t k = 0; k < l; k++) out[o++] = tolower(pkt[i++]); }
  out[o] = 0; if (i + 4 > len) return 0; *qtype = (pkt[i] << 8) | pkt[i + 1]; *qend = i + 4;
  if (o > 4 && strncmp(out, "www.", 4) == 0) { memmove(out, out + 4, o - 3); o -= 4; }
  return o;
}
// Answers an A lookup with `ip` (blocked: 0.0.0.0); any other type gets no records.
static int buildAnswer(int qend, uint16_t qtype, uint32_t ip = 0) {
  buf[2] = 0x81; buf[3] = 0x80; buf[6] = 0; buf[7] = (qtype == 1) ? 1 : 0; buf[8] = 0; buf[9] = 0; buf[10] = 0; buf[11] = 0;
  if (qtype != 1) return qend;
  // TTL 60 s: an unblock or unban takes effect within a minute.
  const uint8_t ans[] = {0xC0,0x0C, 0,1, 0,1, 0,0,0,60, 0,4, 0,0,0,0};
  memcpy(buf + qend, ans, sizeof(ans)); memcpy(buf + qend + sizeof(ans) - 4, &ip, 4);
  return qend + sizeof(ans);
}
// SERVFAIL: the device asks again shortly.
static int buildFailure(int qend) {
  buildAnswer(qend, 0);              // no records
  buf[3] = 0x82;
  return qend;
}
// Forwarding never waits: the query is remembered and its reply relayed when it arrives.
static const int MAX_QUERY = 512;        // queries are tiny; anything longer is dropped
#ifndef MAX_PENDING
#define MAX_PENDING 64         // lookups awaiting the resolver
#endif
static PendingTable<MAX_PENDING> pending;
static int peakWaiting = 0;            // the busiest moment since restart

// One datagram from either side: a client's query, or (upstream) the resolver's reply.
struct Packet { IPAddress from; uint16_t port; bool upstream; };

// The prebuilt IP stack keeps only six unread datagrams per socket, so bursts of queries,
// and of the resolver's replies, were lost. A small task above the stack's priority moves
// each one into a longer buffer the moment it lands.
static const size_t INBOX_BYTES = 8192;        // about a hundred queries; RAM is better left to the network
static MessageBufferHandle_t inbox;            // one writer (receiveTask), one reader (dnsTask)
static int dnsSock = -1, upSock = -1;

static void receiveTask(void*) {
  static Stored in;
  for (;;) {
    fd_set ready; FD_ZERO(&ready); FD_SET(dnsSock, &ready); FD_SET(upSock, &ready);
    if (lwip_select((dnsSock > upSock ? dnsSock : upSock) + 1, &ready, nullptr, nullptr, nullptr) <= 0) { vTaskDelay(1); continue; }
    for (const int sock : {dnsSock, upSock}) {
      if (!FD_ISSET(sock, &ready)) continue;
      sockaddr_in from = {}; socklen_t size = sizeof(from);
      const int n = lwip_recvfrom(sock, in.data, sizeof(in.data), MSG_DONTWAIT, (sockaddr*)&from, &size);
      if (n <= 0) continue;
      in.ip = from.sin_addr.s_addr; in.port = ntohs(from.sin_port); in.upstream = sock == upSock;
      xMessageBufferSend(inbox, &in, offsetof(Stored, data) + n, 0);   // full: drop, the client retries
    }
  }
}
static void sendTo(int sock, const IPAddress& to, uint16_t port, int len) {
  sockaddr_in a = {};
  a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = (uint32_t)to;
  lwip_sendto(sock, buf, len, 0, (sockaddr*)&a, sizeof(a));
}
static void reply(const IPAddress& to, uint16_t port, int len) { sendTo(dnsSock, to, port, len); }
static void sendUpstream(const IPAddress& to, int len) { sendTo(upSock, to, UPSTREAM_PORT, len); }
static int openUdp(uint16_t port) {            // port 0 = any free one
  const int sock = lwip_socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a = {};
  a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_ANY);
  return sock >= 0 && lwip_bind(sock, (sockaddr*)&a, sizeof(a)) == 0 ? sock : -1;
}
static void listenDns() {
  dnsSock = openUdp(DNS_PORT); upSock = openUdp(0);
  inbox = xMessageBufferCreate(INBOX_BYTES);
  if (dnsSock < 0 || upSock < 0 || !inbox ||
      xTaskCreate(receiveTask, "dnsrx", 3072, nullptr, ESP_TASK_TCPIP_PRIO + 1, nullptr) != pdPASS) {
    Serial.println("DNS listen FAILED"); delay(3000); ESP.restart();
  }
}
static int nextPacket(Packet& p) {
  const size_t got = xMessageBufferReceive(inbox, &current, sizeof(current), 0);
  if (got <= offsetof(Stored, data)) return 0;
  p.from = IPAddress(current.ip); p.port = current.port; p.upstream = current.upstream;
  return got - offsetof(Stored, data);
}

// How the resolver is doing. Written by the DNS task, copied by the web side under the lock.
struct Health {
  uint32_t asked, answered;    // lookups sent upstream, and replies to them
  ReplyTimes times;            // how long the last replies took
  uint32_t waiting, sentAt;    // unanswered right now, and when one was last sent
  uint32_t unheard, unheardAt; // sent since the last reply, and when the first of those left
};
static Health health;
static void forwardUpstream(int qlen, int qend, const IPAddress& cip, uint16_t cport, const IPAddress& upstream) {
  const uint16_t wid = (uint16_t)esp_random();    // ESP32's EspClass has no random()
  const uint16_t cid = (uint16_t)((buf[0] << 8) | buf[1]);
  pending.add(wid, cid, (uint32_t)cip, cport, buf + 12, qend - 12, millis(), (uint32_t)upstream);
  buf[0] = wid >> 8; buf[1] = wid & 0xFF;
  const int waiting = pending.waiting(millis());
  {
    StateGuard g;
    if (waiting > peakWaiting) peakWaiting = waiting;
    health.asked++;
    health.waiting = waiting;
    health.sentAt = millis();
    if (!health.unheard++) health.unheardAt = millis();
  }
  sendUpstream(upstream, qlen);
}
static void learnSafeAddress(const PendingQuery& q, int n);
// The board looks up the restricted addresses itself, without waiting for the answer.
static int nameQuestion(const char* name, uint8_t* out) {   // the question for an A record
  int n = 0;
  for (const char* label = name; *label;) {
    const char* dot = strchr(label, '.');
    const int len = dot ? dot - label : strlen(label);
    out[n++] = len; memcpy(out + n, label, len); n += len;
    label += len + (dot ? 1 : 0);
  }
  const uint8_t tail[] = {0, 0, 1, 0, 1};
  memcpy(out + n, tail, sizeof(tail));
  return n + sizeof(tail);
}
static void refreshSafeAddresses() {
  static uint32_t lastMs = 0;
  IPAddress upstream;
  {
    StateGuard g;
    if (!filters.any(FILTER_SAFE_SEARCH)) return;
    bool known = true;
    for (int i = 0; i < SAFE_COUNT; i++) known &= safeAddress[i] || SAFE_TARGETS[i].fallback;
    if (lastMs && millis() - lastMs < (known ? 3600000UL : 10000UL)) return;
    upstream = upstreamDns;
  }
  lastMs = millis() | 1;
  for (int i = 0; i < SAFE_COUNT; i++) {
    memset(buf, 0, 12); buf[2] = 1; buf[5] = 1;            // recursion wanted, one question
    const int qlen = 12 + nameQuestion(SAFE_TARGETS[i].name, buf + 12);
    forwardUpstream(qlen, qlen, IPAddress((uint32_t)0), 0, upstream);
  }
}
static void learnSafeAddress(const PendingQuery& q, int n) {
  const uint32_t ip = firstAddress(buf, n, q.questionLen);
  uint8_t question[64];
  for (int i = 0; ip && i < SAFE_COUNT; i++)
    if (nameQuestion(SAFE_TARGETS[i].name, question) == q.questionLen && !memcmp(question, buf + 12, q.questionLen)) {
      StateGuard g; safeAddress[i] = ip;
    }
}
// The family resolver refused this one: log and count it as blocked, not allowed.
static void noteFiltered(const PendingQuery& q, int n) {
  char domain[256]; uint16_t qtype = 0; int qend = 0;
  if (!parseQuery(buf, n, domain, &qtype, &qend)) return;
  StateGuard g;
  queries.filtered(domain, q.ip);
  Dev* c = getClient(q.ip);
  if (c->allowed) { c->allowed--; c->blocked++; }
  if (totalAllowed) { totalAllowed--; totalBlocked++; }
}
// Only a reply from the resolver asked, carrying the ID and question we sent, is relayed.
static void relayReply(const Packet& p, int n) {
  PendingQuery q;
  if (p.port != UPSTREAM_PORT || !pending.take(buf, n, millis(), (uint32_t)p.from, q)) return;
  {
    StateGuard g;
    const uint32_t took = millis() - q.when;
    health.times.add(took);
    health.answered++;
    health.unheard = 0;
    if (health.waiting) health.waiting--;
  }
  if (!q.ip) { learnSafeAddress(q, n); return; }   // our own lookup: nobody to relay to
  if (q.server == (uint32_t)FAMILY_DNS && isNullAnswer(buf, n, q.questionLen)) noteFiltered(q, n);
  if (n >= MAX_UDP_REPLY) n = truncateReply(buf, q.questionLen);
  buf[0] = q.clientId >> 8; buf[1] = q.clientId & 0xFF;
  reply(IPAddress(q.ip), q.port, n);
}
static void answerQuery(const Packet& p, int qlen) {
  const IPAddress cip = p.from; const uint16_t cport = p.port;
  if (qlen < 13 || qlen > MAX_QUERY || !isPlainQuery(buf, qlen)) return;
  char domain[256]; uint16_t qtype = 0; int qend = qlen;
  size_t dl = parseQuery(buf, qlen, domain, &qtype, &qend);
  bool blocked; IPAddress upstream;
  uint32_t safeIp = 0;
  bool safePending = false;           // restricted, but its address is not known yet
  {
    StateGuard g;
    Dev* c = getClient((uint32_t)cip);
    // Family rules: they beat both lists and stay on while blocking is paused.
    const bool bonus = bonusTime.left(c->mac, uptimeSeconds()) > 0;   // bans lifted, blocks kept
    const Verdict rule = policy.ruleCount() ? policy.judge(c->mac, dl ? domain : "", clockNow(), bonus) : Verdict::None;
    bool ban = rule == Verdict::Banned || (!bonus && banned.has(c->mac, (uint32_t)cip));
    bool ruled = !ban && rule == Verdict::Blocked;
    const bool lists = !ban && rule == Verdict::None && blockingOn && dl && !covers(allowed, domain);
    const bool own = lists && covers(custom, domain);
    const bool listed = own || (lists && numHashes && isBlocked(domain));
    blocked = ban || ruled || listed;
    Outcome outcome = ban ? Outcome::Banned : ruled ? Outcome::RuleBlocked : listed ? (own ? Outcome::OwnListBlocked : Outcome::ListBlocked)
                    : rule == Verdict::Allowed ? Outcome::AllowedByRule : !blockingOn ? Outcome::Paused
                    : dl && covers(allowed, domain) ? Outcome::OnAllowList : Outcome::Allowed;
    if (blocked) { totalBlocked++; c->blocked++; }
    else         { totalAllowed++; c->allowed++; }
    c->activity.count();
    upstream = upstreamDns;
    // Group filters. They stay on while paused; an Allow rule skips the family resolver.
    const uint8_t filter = blocked ? 0 : filters.get(policy.groupOf(c->mac));
    if (filter & FILTER_SAFE_SEARCH && (qtype == 1 || qtype == 28 || qtype == 65)) {   // A, AAAA, HTTPS
      const int t = safeTarget(domain);
      if (t >= 0) {
        safeIp = safeAddress[t] ? safeAddress[t] : SAFE_TARGETS[t].fallback;
        safePending = !safeIp;
        outcome = Outcome::SafeSearch;
      }
    }
    if (filter & FILTER_FAMILY && rule != Verdict::Allowed) {
      upstream = FAMILY_DNS;
      if (outcome != Outcome::SafeSearch) outcome = Outcome::FamilyChecked;
    }
    if (dl) queries.add(domain, (uint32_t)cip, outcome, millis());
    if (listed) recentBlocked.add(domain, (uint32_t)cip, outcome, millis());
  }
  if (blocked) reply(cip, cport, buildAnswer(qend, qtype));
  else if (safeIp) reply(cip, cport, buildAnswer(qend, qtype, safeIp));
  else if (safePending) reply(cip, cport, buildFailure(qend));   // never the unrestricted address
  else forwardUpstream(qlen, qend, cip, cport, upstream);
}
// Drain a whole burst per call (capped) instead of one datagram per call.
static bool handleDns() {
  refreshSafeAddresses();
  bool did = false;
  for (int budget = 0; budget < 64; budget++) {
    Packet p;
    const int n = nextPacket(p); if (n <= 0) break;
    did = true;
    if (p.upstream) relayReply(p, n);
    else answerQuery(p, n);
  }
  return did;
}
// Above loop()'s priority: a stuck web request cannot delay a lookup. It must still sleep
// after every bounded pass, or a flood of queries would starve loop() (web, OTA, BOOT).
static void dnsTask(void*) {
  for (;;) { handleDns(); vTaskDelay(1); }
}
