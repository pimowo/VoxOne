#include <cassert>
#include <stdint.h>
#include <string>
#include <vector>

#include "../src/core/bt_bond_clear_protocol.h"

using voxone::bt_bond_clear::Result;

struct FakeTransport : voxone::bt_bond_clear::Transport {
  std::string input;
  std::vector<std::string> sent;
  uint32_t clock = 0;
  size_t cursor = 0;
  void send(const char* line) override { sent.emplace_back(line); }
  int read() override {
    if (cursor >= input.size()) return -1;
    return static_cast<unsigned char>(input[cursor++]);
  }
  uint32_t nowMs() override { return clock; }
  void idle() override { ++clock; }
};

int main() {
  FakeTransport good;
  good.input =
      "STATUS_BEGIN\nPROTO 2\nCAPS A2DP BT_CTRL_1 AVRCP_STOP_1\n"
      "BT_SESSION 17 4\nSTATUS_END\n"
      "BT_RESULT 16 4 9 BONDS_CLEARED\n"
      "BT_RESULT 17 4 8 BONDS_CLEARED\n"
      "BT_RESULT 17 4 9 ACCEPTED\n"
      "BT_RESULT 17 4 9 BONDS_CLEARED\n";
  assert(voxone::bt_bond_clear::run(good, 9, 5000) == Result::Confirmed);
  assert(good.sent.size() == 2);
  assert(good.sent[0] == "GET_STATUS");
  assert(good.sent[1] == "CLEAR_BONDS_REQ 17 4 9");

  FakeTransport missing;
  assert(voxone::bt_bond_clear::run(missing, 9, 100) ==
         Result::NoCompatibleModule);
  assert(missing.sent.size() == 1);

  FakeTransport unsupported;
  unsupported.input = "STATUS_BEGIN\nCAPS A2DP\nBT_SESSION 17 4\nSTATUS_END\n";
  assert(voxone::bt_bond_clear::run(unsupported, 9, 100) ==
         Result::NoCompatibleModule);
  assert(unsupported.sent.size() == 1);

  FakeTransport rejected;
  rejected.input = "STATUS_BEGIN\nCAPS BT_CTRL_1\nBT_SESSION 17 4\n"
                   "STATUS_END\nBT_RESULT 17 4 9 BONDS_ERROR\n";
  assert(voxone::bt_bond_clear::run(rejected, 9, 100) == Result::Rejected);

  FakeTransport noAck;
  noAck.input = "STATUS_BEGIN\nCAPS BT_CTRL_1\nBT_SESSION 17 4\nSTATUS_END\n";
  assert(voxone::bt_bond_clear::run(noAck, 9, 100) == Result::TimedOut);
}
