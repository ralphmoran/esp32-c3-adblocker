#include <unity.h>
#include <string.h>
#include "group_rules.h"

void setUp() {}
void tearDown() {}

static const uint8_t PHONE[6] = {2,0,0,0,0,1}, LAPTOP[6] = {2,0,0,0,0,2}, NONE[6] = {0};
static const Schedule ALWAYS = {};
enum { SUN, MON, TUE, WED, THU, FRI, SAT };
static const uint8_t WEEKDAYS = 0x3E;                    // Monday to Friday

static Clock at(int day, int hour, int minute = 0, uint32_t epoch = 1000000) {
  return Clock{true, true, epoch, (uint8_t)day, (uint16_t)(hour * 60 + minute)};
}
static const Clock UNKNOWN = {false, false, 0, 0, 0};

static void test_groups_are_created_reused_and_limited() {
  Policy<4> p;
  TEST_ASSERT_EQUAL_INT(1, p.addGroup(" Kids "));
  TEST_ASSERT_EQUAL_STRING("Kids", p.groupName(1));
  TEST_ASSERT_EQUAL_INT(1, p.addGroup("Kids"));
  TEST_ASSERT_EQUAL_INT(0, p.addGroup("   "));
  char n[8];
  for (int i = 2; i <= GROUP_MAX; i++) { snprintf(n, sizeof(n), "g%d", i); TEST_ASSERT_EQUAL_INT(i, p.addGroup(n)); }
  TEST_ASSERT_EQUAL_INT(0, p.addGroup("extra"));
}

static void test_a_device_is_in_one_group_at_most() {
  Policy<4> p;
  const int kids = p.addGroup("Kids"), work = p.addGroup("Work");
  TEST_ASSERT_TRUE(p.assign(PHONE, kids));
  TEST_ASSERT_TRUE(p.assign(PHONE, work));
  TEST_ASSERT_EQUAL_INT(work, p.groupOf(PHONE));
  TEST_ASSERT_TRUE(p.assign(PHONE, 0));
  TEST_ASSERT_EQUAL_INT(0, p.groupOf(PHONE));
  TEST_ASSERT_FALSE(p.assign(NONE, kids));
  TEST_ASSERT_FALSE(p.assign(PHONE, 7));
}

static void test_ban_beats_block_beats_allow() {
  Policy<8> p;
  const int kids = p.addGroup("Kids");
  p.assign(PHONE, kids);
  TEST_ASSERT_TRUE(p.addRule(Action::Allow, kids, NONE, "school.com", ALWAYS));
  TEST_ASSERT_TRUE(p.addRule(Action::Block, kids, NONE, "*.Video.com", ALWAYS));
  TEST_ASSERT_TRUE(p.addRule(Action::Allow, 0, PHONE, "video.com", ALWAYS));
  TEST_ASSERT_TRUE(p.judge(PHONE, "cdn.video.com", UNKNOWN) == Verdict::Blocked);
  TEST_ASSERT_TRUE(p.judge(PHONE, "www2.school.com", UNKNOWN) == Verdict::Allowed);
  TEST_ASSERT_TRUE(p.judge(PHONE, "myvideo.com", UNKNOWN) == Verdict::None);
  TEST_ASSERT_TRUE(p.judge(LAPTOP, "video.com", UNKNOWN) == Verdict::None);
  TEST_ASSERT_TRUE(p.addRule(Action::Ban, 0, PHONE, "", ALWAYS));
  TEST_ASSERT_TRUE(p.judge(PHONE, "school.com", UNKNOWN) == Verdict::Banned);
  TEST_ASSERT_TRUE(p.banned(PHONE, UNKNOWN));
  TEST_ASSERT_FALSE(p.banned(LAPTOP, UNKNOWN));
}

static void test_weekly_hours_including_overnight() {
  const Schedule school = {WEEKDAYS, 8 * 60, 18 * 60, 0, 0};
  TEST_ASSERT_TRUE(school.covers(at(MON, 8), true));
  TEST_ASSERT_TRUE(school.covers(at(FRI, 17, 59), true));
  TEST_ASSERT_FALSE(school.covers(at(FRI, 18), true));
  TEST_ASSERT_FALSE(school.covers(at(SAT, 12), true));
  const Schedule night = {1 << FRI, 21 * 60, 7 * 60, 0, 0};
  TEST_ASSERT_TRUE(night.covers(at(FRI, 23), true));
  TEST_ASSERT_TRUE(night.covers(at(SAT, 6, 59), true));    // still Friday's night
  TEST_ASSERT_FALSE(night.covers(at(SAT, 23), true));
  TEST_ASSERT_FALSE(night.covers(at(FRI, 6), true));       // Thursday's night is not set
}

static void test_dates_and_an_unknown_clock() {
  const Schedule week = {0, 0, 0, 0, 2000};
  TEST_ASSERT_TRUE(week.covers(at(MON, 1, 0, 1999), true));
  TEST_ASSERT_FALSE(week.covers(at(MON, 1, 0, 2000), true));
  const Schedule later = {0, 0, 0, 3000, 0};
  TEST_ASSERT_FALSE(later.covers(at(MON, 1, 0, 2999), true));
  TEST_ASSERT_TRUE(week.covers(UNKNOWN, true));            // dated blocks stay on
  TEST_ASSERT_FALSE(week.covers(UNKNOWN, false));          // dated allows do not
  const Schedule weekly = {WEEKDAYS, 0, 0, 0, 0};
  TEST_ASSERT_FALSE(weekly.covers(UNKNOWN, true));
  Clock noZone = at(MON, 9); noZone.local = false;
  TEST_ASSERT_FALSE(weekly.covers(noZone, true));          // hours mean nothing without a time zone
  TEST_ASSERT_TRUE(weekly.covers(at(MON, 9), true));       // same start and end: all day
}

static void test_rules_are_validated_limited_and_removed() {
  Policy<2> p;
  const int kids = p.addGroup("Kids");
  p.assign(PHONE, kids);
  TEST_ASSERT_FALSE(p.addRule(Action::Block, 0, NONE, "a.com", ALWAYS));
  TEST_ASSERT_FALSE(p.addRule(Action::Block, 5, NONE, "a.com", ALWAYS));
  TEST_ASSERT_FALSE(p.addRule(Action::Block, kids, NONE, "nodot", ALWAYS));
  TEST_ASSERT_FALSE(p.addRule(Action::Ban, kids, NONE, "", Schedule{1, 1500, 0, 0, 0}));
  TEST_ASSERT_FALSE(p.addRule(Action::Ban, kids, NONE, "", Schedule{0, 0, 0, 20, 10}));
  TEST_ASSERT_TRUE(p.addRule(Action::Block, kids, NONE, "a.com", ALWAYS));
  TEST_ASSERT_TRUE(p.addRule(Action::Block, kids, NONE, "a.com", ALWAYS));
  TEST_ASSERT_EQUAL_INT(1, p.ruleCount());
  TEST_ASSERT_TRUE(p.addRule(Action::Ban, 0, PHONE, "ignored.com", ALWAYS));
  TEST_ASSERT_EQUAL_STRING("", p.ruleAt(1).domain);
  TEST_ASSERT_FALSE(p.addRule(Action::Block, kids, NONE, "c.com", ALWAYS));
  TEST_ASSERT_TRUE(p.removeGroup(kids));
  TEST_ASSERT_EQUAL_INT(1, p.ruleCount());
  TEST_ASSERT_TRUE(p.removeRule(p.ruleAt(0).id));
  TEST_ASSERT_FALSE(p.removeRule(999));
  TEST_ASSERT_TRUE(p.judge(PHONE, "a.com", UNKNOWN) == Verdict::None);
}

static void test_ended_rules_are_purged_and_zones_checked() {
  Policy<4> p;
  p.addRule(Action::Ban, 0, PHONE, "", Schedule{0, 0, 0, 0, 100});
  p.addRule(Action::Ban, 0, LAPTOP, "", ALWAYS);
  p.purge(101);
  TEST_ASSERT_EQUAL_INT(1, p.ruleCount());
  TEST_ASSERT_TRUE(validZone("PST8PDT,M3.2.0,M11.1.0"));
  TEST_ASSERT_TRUE(validZone("<-03>3"));
  TEST_ASSERT_FALSE(validZone("a b"));
  TEST_ASSERT_FALSE(validZone(""));
}

static void test_group_filters_are_bounded() {
  GroupFilters f = {};
  TEST_ASSERT_FALSE(f.set(0, 1));
  TEST_ASSERT_FALSE(f.set(GROUP_MAX + 1, 1));
  TEST_ASSERT_FALSE(f.set(1, 4));
  TEST_ASSERT_TRUE(f.set(2, FILTER_FAMILY));
  TEST_ASSERT_EQUAL_INT(FILTER_FAMILY, f.get(2));
  TEST_ASSERT_EQUAL_INT(0, f.get(0));
  TEST_ASSERT_TRUE(f.any(FILTER_FAMILY));
  TEST_ASSERT_FALSE(f.any(FILTER_SAFE_SEARCH));
}

static void test_rules_saved_by_the_previous_version_are_kept() {
  static PolicyV1<4> old;
  strcpy(old.groups[0], "Kids");
  memcpy(old.member[0].mac, PHONE, 6); old.member[0].group = 1; old.members = 1;
  old.rule[0].group = 1; strcpy(old.rule[0].domain, "video.com");
  memcpy(old.rule[1].mac, LAPTOP, 6); strcpy(old.rule[1].domain, "game.com");
  old.rules = 2;
  Policy<4> p;
  TEST_ASSERT_TRUE(p.import(old));
  TEST_ASSERT_TRUE(p.judge(PHONE, "video.com", UNKNOWN) == Verdict::Blocked);
  TEST_ASSERT_TRUE(p.judge(LAPTOP, "game.com", UNKNOWN) == Verdict::Blocked);
  old.rules = 99;
  Policy<4> q;
  TEST_ASSERT_FALSE(q.import(old));
}

static void test_wildcard_entries() {
  char out[DOMAIN_MAX + 1];
  TEST_ASSERT_TRUE(normalizeEntry(" RR*---sn* ", out));
  TEST_ASSERT_EQUAL_STRING("rr*---sn*", out);
  TEST_ASSERT_TRUE(normalizeEntry("*.Example.com", out));       // still a plain domain
  TEST_ASSERT_EQUAL_STRING("example.com", out);
  TEST_ASSERT_FALSE(normalizeEntry("*", out));
  TEST_ASSERT_FALSE(normalizeEntry("*ab*", out));               // too short
  TEST_ASSERT_FALSE(normalizeEntry("*com*", out));              // too broad
  TEST_ASSERT_FALSE(normalizeEntry("bad/*name", out));
  TEST_ASSERT_TRUE(matches("rr*---sn*", "rr3---sn-abc.googlevideo.com"));
  TEST_ASSERT_TRUE(matches("*googlevideo*", "rr3---sn-abc.googlevideo.com"));
  TEST_ASSERT_FALSE(matches("rr3---sn*", "rr4---sn-abc.googlevideo.com"));
  TEST_ASSERT_FALSE(matches("*video", "video.example.com"));
  TEST_ASSERT_TRUE(matches("example.com", "a.example.com"));
  TEST_ASSERT_FALSE(matches("example.com", "badexample.com"));
}
static void test_pattern_set() {
  PatternSet<2> set;
  TEST_ASSERT_TRUE(set.add("*ads*"));
  TEST_ASSERT_TRUE(set.add("track*"));
  TEST_ASSERT_FALSE(set.add("*more*"));
  TEST_ASSERT_TRUE(set.matches("my.ads.net"));
  set.remove("*ads*");
  TEST_ASSERT_FALSE(set.matches("my.ads.net"));
  TEST_ASSERT_TRUE(set.matches("tracker.io"));
  set.clear();
  TEST_ASSERT_FALSE(set.matches("tracker.io"));
}
static void test_pattern_rules_and_clearing() {
  static Policy<4> policy;
  const uint8_t mac[6] = {2, 0, 0, 0, 0, 1};
  const Clock now = {};
  const Schedule always = {};
  TEST_ASSERT_TRUE(policy.addRule(Action::Block, 0, mac, "*googlevideo*", always));
  TEST_ASSERT_TRUE(policy.addRule(Action::Ban, 0, mac, "", always));
  TEST_ASSERT_TRUE(policy.addRule(Action::Allow, 0, mac, "school.example", always));
  TEST_ASSERT_TRUE(policy.judge(mac, "a.googlevideo.com", now) == Verdict::Banned);
  policy.removeAll(Action::Block);
  TEST_ASSERT_EQUAL(2, policy.ruleCount());
}
static void test_rules_for_everyone_and_lifted_bans() {
  static Policy<4> policy;
  const uint8_t unknown[6] = {};
  const uint8_t mac[6] = {2, 0, 0, 0, 0, 1};
  const Clock now = {};
  const Schedule always = {};
  TEST_ASSERT_TRUE(policy.addRule(Action::Block, EVERYONE, unknown, "video.example", always));
  TEST_ASSERT_TRUE(policy.judge(mac, "a.video.example", now) == Verdict::Blocked);
  TEST_ASSERT_TRUE(policy.judge(unknown, "video.example", now) == Verdict::Blocked);
  TEST_ASSERT_TRUE(policy.addRule(Action::Ban, EVERYONE, unknown, "", always));
  TEST_ASSERT_TRUE(policy.judge(mac, "other.example", now) == Verdict::Banned);
  TEST_ASSERT_TRUE(policy.judge(mac, "other.example", now, true) == Verdict::None);     // bonus time
  TEST_ASSERT_TRUE(policy.judge(mac, "video.example", now, true) == Verdict::Blocked);  // blocks stay
  TEST_ASSERT_TRUE(policy.valid());
}
int main() {
  UNITY_BEGIN();
  RUN_TEST(test_groups_are_created_reused_and_limited);
  RUN_TEST(test_a_device_is_in_one_group_at_most);
  RUN_TEST(test_ban_beats_block_beats_allow);
  RUN_TEST(test_weekly_hours_including_overnight);
  RUN_TEST(test_dates_and_an_unknown_clock);
  RUN_TEST(test_rules_are_validated_limited_and_removed);
  RUN_TEST(test_ended_rules_are_purged_and_zones_checked);
  RUN_TEST(test_group_filters_are_bounded);
  RUN_TEST(test_rules_saved_by_the_previous_version_are_kept);
  RUN_TEST(test_wildcard_entries);
  RUN_TEST(test_pattern_set);
  RUN_TEST(test_pattern_rules_and_clearing);
  RUN_TEST(test_rules_for_everyone_and_lifted_bans);
  return UNITY_END();
}
