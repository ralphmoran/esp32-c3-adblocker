// Device groups and per-device or per-group blocks. Pure: no Arduino calls, host-tested.
// Devices are known by MAC, so rules follow them across addresses.
#pragma once
#include "dns_rules.h"
#include "domain_rules.h"

static const int GROUP_MAX = 8;
static const int MEMBER_MAX = 32;

struct Member { uint8_t mac[6]; uint8_t group; };
struct Rule { uint8_t group; uint8_t mac[6]; char domain[DOMAIN_MAX + 1]; };   // group 0: the MAC

// Plain data only, so it is saved and loaded as one block.
template <int RULES>
class Policy {
public:
  // Group ids are 1..GROUP_MAX. Returns the id, or 0 if the name is empty or all are taken.
  int addGroup(const char* raw) {
    char name[NAME_MAX_LEN + 1]; cleanName(raw, name);
    if (!*name) return 0;
    for (int id = 1; id <= GROUP_MAX; id++) if (!strcmp(groups[id - 1], name)) return id;
    for (int id = 1; id <= GROUP_MAX; id++)
      if (!exists(id)) { memcpy(groups[id - 1], name, sizeof(name)); return id; }
    return 0;
  }
  bool exists(int id) const { return id >= 1 && id <= GROUP_MAX && groups[id - 1][0]; }
  const char* groupName(int id) const { return exists(id) ? groups[id - 1] : ""; }
  bool removeGroup(int id) {                       // its members and rules go with it
    if (!exists(id)) return false;
    groups[id - 1][0] = 0;
    for (int i = 0; i < members; ) if (member[i].group == id) member[i] = member[--members]; else i++;
    for (int i = 0; i < rules; ) if (rule[i].group == id) rule[i] = rule[--rules]; else i++;
    return true;
  }

  int groupOf(const uint8_t* mac) const { const int i = memberIndex(mac); return i < 0 ? 0 : member[i].group; }
  bool assign(const uint8_t* mac, int id) {        // id 0 leaves any group
    if (!macKnown(mac) || (id && !exists(id))) return false;
    int i = memberIndex(mac);
    if (!id) { if (i >= 0) member[i] = member[--members]; return true; }
    if (i < 0) { if (members >= MEMBER_MAX) return false; i = members++; memcpy(member[i].mac, mac, 6); }
    member[i].group = (uint8_t)id;
    return true;
  }

  // Target: a group id, or group 0 with a device's MAC.
  bool addRule(int id, const uint8_t* mac, const char* raw) {
    char d[DOMAIN_MAX + 1];
    if (!normalizeDomain(raw, d) || (id ? !exists(id) : !macKnown(mac))) return false;
    if (ruleIndex(id, mac, d) >= 0) return true;
    if (rules >= RULES) return false;
    Rule& r = rule[rules++];
    r.group = (uint8_t)id; memset(r.mac, 0, 6); if (!id) memcpy(r.mac, mac, 6);
    memcpy(r.domain, d, sizeof(d));
    return true;
  }
  bool removeRule(int id, const uint8_t* mac, const char* raw) {
    char d[DOMAIN_MAX + 1];
    if (!normalizeDomain(raw, d)) return false;
    const int i = ruleIndex(id, mac, d);
    if (i < 0) return false;
    rule[i] = rule[--rules];
    return true;
  }
  // Does a rule for this device, or its group, cover the domain or a parent of it?
  bool blocks(const uint8_t* mac, const char* domain) const {
    if (!rules || !macKnown(mac)) return false;    // the usual case costs one compare
    const int id = groupOf(mac);
    for (int i = 0; i < rules; i++) {
      const Rule& r = rule[i];
      if (r.group ? r.group != id : memcmp(r.mac, mac, 6) != 0) continue;
      if (covers(r.domain, domain)) return true;
    }
    return false;
  }
  int ruleCount() const { return rules; }
  const Rule& ruleAt(int i) const { return rule[i]; }

  // After loading from flash: never trust counts or terminators.
  bool valid() {
    if (members < 0 || members > MEMBER_MAX || rules < 0 || rules > RULES) return false;
    for (int i = 0; i < GROUP_MAX; i++) groups[i][NAME_MAX_LEN] = 0;
    for (int i = 0; i < rules; i++) rule[i].domain[DOMAIN_MAX] = 0;
    return true;
  }

private:
  static bool covers(const char* parent, const char* domain) {
    const size_t p = strlen(parent), d = strlen(domain);
    return d >= p && !strcmp(domain + d - p, parent) && (d == p || domain[d - p - 1] == '.');
  }
  int memberIndex(const uint8_t* mac) const {
    for (int i = 0; i < members; i++) if (!memcmp(member[i].mac, mac, 6)) return i;
    return -1;
  }
  int ruleIndex(int id, const uint8_t* mac, const char* d) const {
    for (int i = 0; i < rules; i++)
      if (rule[i].group == id && (id || !memcmp(rule[i].mac, mac, 6)) && !strcmp(rule[i].domain, d)) return i;
    return -1;
  }
  char groups[GROUP_MAX][NAME_MAX_LEN + 1] = {};
  Member member[MEMBER_MAX] = {};
  Rule rule[RULES] = {};
  int members = 0, rules = 0;
};
