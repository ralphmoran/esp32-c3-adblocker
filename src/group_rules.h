// Device groups and per-device or per-group blocks. Pure: no Arduino calls, host-tested.
// Devices are known by MAC, so rules follow them across addresses.
#pragma once
#include "dns_rules.h"
#include "domain_rules.h"

static const int GROUP_MAX = 8;
static const int EVERYONE = GROUP_MAX + 1;   // a rule for every device
static const int MEMBER_MAX = 32;

struct Member { uint8_t mac[6]; uint8_t group; };

enum class Action : uint8_t { Ban, Block, Allow };   // Ban stops every lookup
enum class Verdict { None, Banned, Blocked, Allowed };

struct Clock {
  bool set;          // the time is known
  bool local;        // and a time zone was chosen, so day and minute mean something
  uint32_t epoch;
  uint8_t day;       // 0 = Sunday
  uint16_t minute;   // since local midnight
};

// All zeros means always. Weekly hours and a date range may be combined.
struct Schedule {
  uint8_t days;            // bit 0 = Sunday; 0 = no weekly limit
  uint16_t start, end;     // minutes; end before start runs overnight; equal is all day
  uint32_t from, until;    // epoch seconds; 0 = open

  bool valid() const { return days < 128 && start < 1440 && end < 1440 && (!until || until > from); }
  // `restricts`: whether this is a ban or block, which should err towards staying on.
  bool covers(const Clock& now, bool restricts) const {
    const bool dated = from || until;
    if (days && !(now.set && now.local)) return false;          // weekly hours wait for the clock
    if (dated && !now.set) return restricts;
    if ((from && now.epoch < from) || (until && now.epoch >= until)) return false;
    if (!days) return true;
    const bool today = days & (1 << now.day), yesterday = days & (1 << ((now.day + 6) % 7));
    if (start == end) return today;
    if (start < end) return today && now.minute >= start && now.minute < end;
    return (today && now.minute >= start) || (yesterday && now.minute < end);
  }
};

struct Rule {
  uint16_t id;
  Action action;
  uint8_t group;           // 0: the device in `mac`
  uint8_t mac[6];
  Schedule when;
  char domain[DOMAIN_MAX + 1];   // empty for a ban
};

// The layout the previous build saved; kept so an upgrade does not lose rules.
struct RuleV1 { uint8_t group; uint8_t mac[6]; char domain[DOMAIN_MAX + 1]; };
template <int RULES>
struct PolicyV1 {
  char groups[GROUP_MAX][NAME_MAX_LEN + 1];
  Member member[MEMBER_MAX];
  RuleV1 rule[RULES];
  int members, rules;
};

// A POSIX time zone string such as "PST8PDT,M3.2.0,M11.1.0".
inline bool validZone(const char* z) {
  const size_t n = strlen(z);
  if (n < 3 || n > 48) return false;
  return strspn(z, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789<>+-,./:") == n;
}

// What a group's lookups get, beyond the rules. Saved as one small block.
enum { FILTER_SAFE_SEARCH = 1, FILTER_FAMILY = 2 };
struct GroupFilters {
  uint8_t flags[GROUP_MAX];
  uint8_t get(int id) const { return id >= 1 && id <= GROUP_MAX ? flags[id - 1] : 0; }
  bool set(int id, int value) {
    if (id < 1 || id > GROUP_MAX || value < 0 || value > (FILTER_SAFE_SEARCH | FILTER_FAMILY)) return false;
    flags[id - 1] = (uint8_t)value;
    return true;
  }
  bool any(uint8_t flag) const {
    for (uint8_t f : flags) if (f & flag) return true;
    return false;
  }
};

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
  bool addRule(Action action, int id, const uint8_t* mac, const char* raw, const Schedule& when) {
    Rule r = {};
    if (action != Action::Ban && !normalizeEntry(raw, r.domain)) return false;
    if (!when.valid() || (id != EVERYONE && (id ? !exists(id) : !macKnown(mac)))) return false;
    r.action = action; r.group = (uint8_t)id; r.when = when;
    if (!id) memcpy(r.mac, mac, 6);
    for (int i = 0; i < rules; i++) if (same(rule[i], r)) return true;
    if (rules >= RULES) return false;
    if (!++lastId) ++lastId;                           // 0 is never an id
    r.id = lastId;
    rule[rules++] = r;
    return true;
  }
  bool removeRule(int ruleId) {
    for (int i = 0; i < rules; i++)
      if (rule[i].id == ruleId) { rule[i] = rule[--rules]; return true; }
    return false;
  }
  void removeAll(Action action) {
    for (int i = rules - 1; i >= 0; i--)
      if (rule[i].action == action) rule[i] = rule[--rules];
  }
  // Drops rules whose end date has passed, so they stop using slots.
  void purge(uint32_t now) {
    for (int i = rules - 1; i >= 0; i--)
      if (rule[i].when.until && rule[i].when.until <= now) rule[i] = rule[--rules];
  }
  // A ban beats a block, which beats an allow.
  Verdict judge(const uint8_t* mac, const char* domain, const Clock& now, bool bansLifted = false) const {
    if (!rules) return Verdict::None;                      // the usual case costs one compare
    const int id = groupOf(mac);
    Verdict verdict = Verdict::None;
    for (int i = 0; i < rules; i++) {
      const Rule& r = rule[i];
      if (!targets(r, mac, id) || !r.when.covers(now, r.action != Action::Allow)) continue;
      if (r.action == Action::Ban) { if (bansLifted) continue; return Verdict::Banned; }
      if (!matches(r.domain, domain)) continue;
      if (r.action == Action::Block) verdict = Verdict::Blocked;
      else if (verdict == Verdict::None) verdict = Verdict::Allowed;
    }
    return verdict;
  }
  bool banned(const uint8_t* mac, const Clock& now) const { return judge(mac, "", now) == Verdict::Banned; }
  int ruleCount() const { return rules; }
  const Rule& ruleAt(int i) const { return rule[i]; }

  bool import(const PolicyV1<RULES>& old) {
    if (old.members < 0 || old.members > MEMBER_MAX || old.rules < 0 || old.rules > RULES) return false;
    memcpy(groups, old.groups, sizeof(groups));
    memcpy(member, old.member, sizeof(member));
    members = old.members; rules = 0;
    for (int i = 0; i < old.rules; i++) {
      Rule r = {};
      r.id = ++lastId; r.action = Action::Block; r.group = old.rule[i].group;
      memcpy(r.mac, old.rule[i].mac, 6);
      memcpy(r.domain, old.rule[i].domain, DOMAIN_MAX);
      rule[rules++] = r;
    }
    return valid();
  }

  // After loading from flash: never trust counts or terminators.
  bool valid() {
    if (members < 0 || members > MEMBER_MAX || rules < 0 || rules > RULES) return false;
    for (int i = 0; i < GROUP_MAX; i++) groups[i][NAME_MAX_LEN] = 0;
    for (int i = 0; i < rules; i++) {
      Rule& r = rule[i];
      r.domain[DOMAIN_MAX] = 0;
      if ((uint8_t)r.action > (uint8_t)Action::Allow || r.group > EVERYONE || !r.when.valid()) return false;
    }
    return true;
  }

private:
  static bool targets(const Rule& r, const uint8_t* mac, int id) {
    return r.group == EVERYONE || (r.group ? r.group == id : !memcmp(r.mac, mac, 6));
  }
  static bool same(const Rule& a, const Rule& b) {
    return a.action == b.action && a.group == b.group && !memcmp(a.mac, b.mac, 6) && !strcmp(a.domain, b.domain) &&
           a.when.days == b.when.days && a.when.start == b.when.start && a.when.end == b.when.end &&
           a.when.from == b.when.from && a.when.until == b.when.until;
  }
  int memberIndex(const uint8_t* mac) const {
    for (int i = 0; i < members; i++) if (!memcmp(member[i].mac, mac, 6)) return i;
    return -1;
  }
  char groups[GROUP_MAX][NAME_MAX_LEN + 1] = {};
  Member member[MEMBER_MAX] = {};
  Rule rule[RULES] = {};
  int members = 0, rules = 0;
  uint16_t lastId = 0;
};
