// Wi-Fi failure reasons and their on-screen text
#include <unity.h>

#include "wifi_problem.h"

using namespace tide;

void setUp() {}
void tearDown() {}

void test_no_reason_means_the_join_timed_out() {
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::NoAnswer), static_cast<int>(classifyWifiFailure(0)));
}

void test_password_failures() {
  for (uint8_t reason : {WIFI_REASON_CODE_AUTH_FAIL, WIFI_REASON_CODE_4WAY_HANDSHAKE_TIMEOUT,
                         WIFI_REASON_CODE_HANDSHAKE_TIMEOUT, WIFI_REASON_CODE_MIC_FAILURE}) {
    TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::PasswordRejected), static_cast<int>(classifyWifiFailure(reason)));
  }
}

void test_network_gone_before_the_join() {
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::NoKnownNetwork),
                    static_cast<int>(classifyWifiFailure(WIFI_REASON_CODE_NO_AP_FOUND)));
}

void test_other_reasons_are_a_refusal() {
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::Refused), static_cast<int>(classifyWifiFailure(1)));   // unspecified
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::Refused), static_cast<int>(classifyWifiFailure(5)));   // too many devices
  TEST_ASSERT_EQUAL(static_cast<int>(WifiProblem::Refused), static_cast<int>(classifyWifiFailure(203))); // association failed
}

// Only ASCII and the ellipsis, which the fonts have (newlines separate paragraphs)
void assertScreenSafe(const std::string& text) {
  const std::string ellipsis = "\xE2\x80\xA6";
  std::string rest = text;
  for (size_t at; (at = rest.find(ellipsis)) != std::string::npos;) rest.erase(at, ellipsis.size());
  for (unsigned char c : rest) TEST_ASSERT_TRUE(c == '\n' || (c >= 0x20 && c <= 0x7E));
}

void test_no_saved_network_names_saved_and_seen() {
  const std::string text = noSavedNetworkScreenText({"Home", "Library Guest"}, {{"Library-Guest", -55}, {"Cafe", -70}});
  TEST_ASSERT_EQUAL_STRING(
      "No saved Wi-Fi network in range. Trying again\xE2\x80\xA6\n\n"
      "Saved networks: \"Home\", \"Library Guest\".\n\n"
      "2.4 GHz networks the board sees: \"Library-Guest\", \"Cafe\".",
      text.c_str());
  assertScreenSafe(text);
}

void test_join_failure_names_the_network() {
  TEST_ASSERT_EQUAL_STRING(
      "Couldn't join \"Library Guest\": it rejected the password. Check this network's password in "
      "config.local.h.\n\nTrying again\xE2\x80\xA6",
      joinFailuresScreenText({{"Library Guest", WifiProblem::PasswordRejected}}).c_str());
}

void test_join_failures_one_paragraph_per_network() {
  const std::string text = joinFailuresScreenText({{"Home", WifiProblem::NoAnswer}, {"Lab", WifiProblem::Refused}});
  const size_t home = text.find("Couldn't join \"Home\": it didn't answer");
  const size_t lab = text.find("\n\nCouldn't join \"Lab\": it refused the connection");
  TEST_ASSERT_NOT_EQUAL(std::string::npos, home);
  TEST_ASSERT_NOT_EQUAL(std::string::npos, lab);
  TEST_ASSERT_TRUE(home < lab);
  TEST_ASSERT_NOT_EQUAL(std::string::npos, text.find("MAC address"));
  assertScreenSafe(text);
  for (WifiProblem p : {WifiProblem::None, WifiProblem::NoKnownNetwork, WifiProblem::PasswordRejected,
                        WifiProblem::Refused, WifiProblem::NoAnswer}) {
    assertScreenSafe(joinFailuresScreenText({{"X", p}}));
  }
}

void test_join_failures_at_most_three_then_how_many_more() {
  const std::vector<JoinFailure> failures = {{"A", WifiProblem::NoAnswer}, {"B", WifiProblem::NoAnswer},
                                             {"C", WifiProblem::NoAnswer}, {"D", WifiProblem::NoAnswer},
                                             {"E", WifiProblem::NoAnswer}};
  const std::string text = joinFailuresScreenText(failures);
  TEST_ASSERT_NOT_EQUAL(std::string::npos, text.find("\"C\""));
  TEST_ASSERT_EQUAL(std::string::npos, text.find("\"D\""));
  TEST_ASSERT_NOT_EQUAL(std::string::npos,
                        text.find("\n\nAnd 2 more saved networks couldn't be joined (see the serial log).\n\nTrying again"));
  TEST_ASSERT_NOT_EQUAL(std::string::npos, joinFailuresScreenText(failures, 4).find("And 1 more saved network couldn't"));
}

void test_no_internet_mentions_sign_in_page_and_mac() {
  const std::string text = noInternetScreenText("Library Guest");
  TEST_ASSERT_EQUAL(0, text.find("Joined \"Library Guest\", but can't reach the internet"));
  TEST_ASSERT_NOT_EQUAL(std::string::npos, text.find("sign-in"));
  TEST_ASSERT_NOT_EQUAL(std::string::npos, text.find("MAC address"));
  assertScreenSafe(text);
}

void test_mac_address_text() {
  const uint8_t mac[6] = {0x02, 0x00, 0x5e, 0xab, 0xcd, 0x0f};
  TEST_ASSERT_EQUAL_STRING("Wi-Fi MAC address: 02:00:5E:AB:CD:0F", macAddressScreenText(mac).c_str());
}

void test_log_text() {
  TEST_ASSERT_EQUAL_STRING("no saved network in range", wifiProblemLogText(WifiProblem::NoKnownNetwork).c_str());
  TEST_ASSERT_EQUAL_STRING("password rejected", wifiProblemLogText(WifiProblem::PasswordRejected).c_str());
}

void test_seen_networks_strongest_first_each_once() {
  const std::vector<SeenNetwork> seen = {
      {"Cafe", -70}, {"Library Guest", -60}, {"Cafe", -50}, {"Lab", -80}};
  TEST_ASSERT_EQUAL_STRING("2.4 GHz networks the board sees: \"Cafe\", \"Library Guest\", \"Lab\".",
                           seenNetworksScreenText(seen).c_str());
}

void test_seen_networks_none() {
  TEST_ASSERT_EQUAL_STRING("The board sees no 2.4 GHz Wi-Fi networks.", seenNetworksScreenText({}).c_str());
  TEST_ASSERT_EQUAL_STRING("networks seen: none", seenNetworksLogText({}).c_str());
}

void test_seen_networks_more_and_hidden() {
  const std::vector<SeenNetwork> seen = {{"A", -40}, {"", -45}, {"B", -50}, {"C", -60}, {"", -70}};
  TEST_ASSERT_EQUAL_STRING("2.4 GHz networks the board sees: \"A\", \"B\", and 1 more and 2 hidden networks.",
                           seenNetworksScreenText(seen, 2).c_str());
  TEST_ASSERT_EQUAL_STRING("2.4 GHz networks the board sees: \"A\", \"B\", \"C\", and 2 hidden networks.",
                           seenNetworksScreenText(seen).c_str());
}

void test_seen_networks_only_hidden() {
  TEST_ASSERT_EQUAL_STRING("2.4 GHz networks the board sees: 1 hidden network.",
                           seenNetworksScreenText({{"", -60}}).c_str());
  TEST_ASSERT_EQUAL_STRING("networks seen: 1 hidden network", seenNetworksLogText({{"", -60}}).c_str());
}

void test_seen_networks_names_shown_exactly() {
  // A trailing space stays visible inside the quotes; non-ASCII bytes (here "é") become '?'
  const std::vector<SeenNetwork> seen = {{"Guest ", -60}, {"Caf\xC3\xA9", -70}};
  TEST_ASSERT_EQUAL_STRING("2.4 GHz networks the board sees: \"Guest \", \"Caf??\".",
                           seenNetworksScreenText(seen).c_str());
}

void test_seen_networks_log_lists_all_with_strength() {
  const std::vector<SeenNetwork> seen = {{"B", -70}, {"A", -50}, {"", -80}};
  TEST_ASSERT_EQUAL_STRING("networks seen: \"A\" -50 dBm, \"B\" -70 dBm, 1 hidden network",
                           seenNetworksLogText(seen).c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_no_reason_means_the_join_timed_out);
  RUN_TEST(test_password_failures);
  RUN_TEST(test_network_gone_before_the_join);
  RUN_TEST(test_other_reasons_are_a_refusal);
  RUN_TEST(test_no_saved_network_names_saved_and_seen);
  RUN_TEST(test_join_failure_names_the_network);
  RUN_TEST(test_join_failures_one_paragraph_per_network);
  RUN_TEST(test_join_failures_at_most_three_then_how_many_more);
  RUN_TEST(test_no_internet_mentions_sign_in_page_and_mac);
  RUN_TEST(test_mac_address_text);
  RUN_TEST(test_log_text);
  RUN_TEST(test_seen_networks_strongest_first_each_once);
  RUN_TEST(test_seen_networks_none);
  RUN_TEST(test_seen_networks_more_and_hidden);
  RUN_TEST(test_seen_networks_only_hidden);
  RUN_TEST(test_seen_networks_names_shown_exactly);
  RUN_TEST(test_seen_networks_log_lists_all_with_strength);
  return UNITY_END();
}
