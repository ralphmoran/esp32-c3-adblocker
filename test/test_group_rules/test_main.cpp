#include <unity.h>
#include <string.h>
#include "group_rules.h"

void setUp() {}
void tearDown() {}

static const uint8_t PHONE[6] = {2,0,0,0,0,1}, LAPTOP[6] = {2,0,0,0,0,2}, NONE[6] = {0};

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
  TEST_ASSERT_FALSE(p.assign(NONE, kids));       // MAC unknown
  TEST_ASSERT_FALSE(p.assign(PHONE, 7));         // no such group
}

static void test_rules_apply_to_their_target_and_subdomains() {
  Policy<4> p;
  const int kids = p.addGroup("Kids");
  p.assign(PHONE, kids);
  TEST_ASSERT_TRUE(p.addRule(kids, NONE, "*.Video.com"));
  TEST_ASSERT_TRUE(p.addRule(0, LAPTOP, "game.com"));
  TEST_ASSERT_TRUE(p.blocks(PHONE, "video.com"));
  TEST_ASSERT_TRUE(p.blocks(PHONE, "cdn.video.com"));
  TEST_ASSERT_FALSE(p.blocks(PHONE, "myvideo.com"));
  TEST_ASSERT_FALSE(p.blocks(LAPTOP, "video.com"));
  TEST_ASSERT_TRUE(p.blocks(LAPTOP, "game.com"));
  TEST_ASSERT_FALSE(p.blocks(PHONE, "game.com"));
  TEST_ASSERT_FALSE(p.blocks(NONE, "video.com"));
}

static void test_rule_limits_removal_and_group_deletion() {
  Policy<2> p;
  const int kids = p.addGroup("Kids");
  p.assign(PHONE, kids);
  TEST_ASSERT_FALSE(p.addRule(0, NONE, "a.com"));
  TEST_ASSERT_FALSE(p.addRule(5, NONE, "a.com"));
  TEST_ASSERT_FALSE(p.addRule(kids, NONE, "nodot"));
  TEST_ASSERT_TRUE(p.addRule(kids, NONE, "a.com"));
  TEST_ASSERT_TRUE(p.addRule(kids, NONE, "a.com"));      // already there
  TEST_ASSERT_TRUE(p.addRule(0, PHONE, "b.com"));
  TEST_ASSERT_FALSE(p.addRule(0, PHONE, "c.com"));       // full
  TEST_ASSERT_TRUE(p.removeGroup(kids));
  TEST_ASSERT_EQUAL_INT(0, p.groupOf(PHONE));
  TEST_ASSERT_EQUAL_INT(1, p.ruleCount());               // the device rule stays
  TEST_ASSERT_TRUE(p.removeRule(0, PHONE, "b.com"));
  TEST_ASSERT_FALSE(p.blocks(PHONE, "b.com"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_groups_are_created_reused_and_limited);
  RUN_TEST(test_a_device_is_in_one_group_at_most);
  RUN_TEST(test_rules_apply_to_their_target_and_subdomains);
  RUN_TEST(test_rule_limits_removal_and_group_deletion);
  return UNITY_END();
}
