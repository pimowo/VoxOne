#include <cassert>
#include <fstream>
#include <iterator>
#include <string>

namespace {
std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
}  // namespace

// VoxOneBT UART contract: UART1 at 921600 8N1 on the board-descriptor pins;
// on L0 the link uses RX15/TX16.
int main() {
  const auto btLink = readFile("src/core/bt_link.cpp");
  assert(btLink.find("serial_(1)") != std::string::npos);
  assert(btLink.find("currentHardware().btUart") != std::string::npos);
  assert(btLink.find("static constexpr uint32_t BtLinkBaud = 921600") !=
         std::string::npos);
  assert(btLink.find("serial_.begin(BtLinkBaud, SERIAL_8N1, uart.rx, uart.tx)") !=
         std::string::npos);
  const auto l0 = readFile("profiles/l0.h");
  assert(l0.find("#define VOXONE_BT_UART_RX_PIN 15") != std::string::npos);
  assert(l0.find("#define VOXONE_BT_UART_TX_PIN 16") != std::string::npos);
}
