#include <unity.h>
#include "safe_search.h"

void setUp() {}
void tearDown() {}

static void test_only_search_and_youtube_hosts_are_redirected() {
  TEST_ASSERT_EQUAL_INT(SAFE_GOOGLE, safeTarget("www.google.com"));
  TEST_ASSERT_EQUAL_INT(SAFE_GOOGLE, safeTarget("google.co.uk"));
  TEST_ASSERT_EQUAL_INT(SAFE_GOOGLE, safeTarget("www.google.com.mx"));
  TEST_ASSERT_EQUAL_INT(SAFE_YOUTUBE, safeTarget("www.youtube.com"));
  TEST_ASSERT_EQUAL_INT(SAFE_BING, safeTarget("www.bing.com"));
  TEST_ASSERT_EQUAL_INT(SAFE_DUCK, safeTarget("duckduckgo.com"));
  // As the DNS parser hands them over, with "www." removed.
  TEST_ASSERT_EQUAL_INT(SAFE_YOUTUBE, safeTarget("youtube-nocookie.com"));
  TEST_ASSERT_EQUAL_INT(SAFE_BING, safeTarget("bing.com"));
  TEST_ASSERT_EQUAL_INT(SAFE_DUCK, safeTarget("lite.duckduckgo.com"));
  const char* others[] = {"mail.google.com", "google.dev", "google.com.evil.example", "notgoogle.com",
                          "forcesafesearch.google.com", "restrict.youtube.com", "i.ytimg.com", ""};
  for (const char* h : others) TEST_ASSERT_EQUAL_INT(-1, safeTarget(h));
}

static void test_the_first_ipv4_address_is_read_past_a_cname() {
  const uint8_t reply[] = {0,1, 0x81,0x80, 0,1, 0,2, 0,0, 0,0,
    1,'a', 0, 0,1, 0,1,                                    // question (7 bytes)
    0xC0,12, 0,5, 0,1, 0,0,0,60, 0,3, 1,'b', 0,            // CNAME
    0xC0,31, 0,1, 0,1, 0,0,0,60, 0,4, 150,171,27,16};
  TEST_ASSERT_EQUAL_UINT32(SAFE_IP(150, 171, 27, 16), firstAddress(reply, sizeof(reply), 7));
  for (int cut = 0; cut < (int)sizeof(reply); cut++) TEST_ASSERT_EQUAL_UINT32(0, firstAddress(reply, cut, 7));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_only_search_and_youtube_hosts_are_redirected);
  RUN_TEST(test_the_first_ipv4_address_is_read_past_a_cname);
  return UNITY_END();
}
