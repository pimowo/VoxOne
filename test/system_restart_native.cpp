#include "../src/core/system_restart.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <string>

static std::string read(const char* path) {
  std::ifstream file(path);
  assert(file.good());
  return {std::istreambuf_iterator<char>(file), {}};
}

int main() {
  SystemRestartDeadline idle;
  assert(!idle.due(0) && !idle.due(0xffffffffU));
  assert(idle.request(100));
  assert(!idle.due(1599));
  assert(!idle.request(1500)); // A retry cannot postpone the first deadline.
  assert(idle.due(1600));
  SystemRestartDeadline wrap;
  assert(wrap.request(0xffffff00U));
  assert(!wrap.due(0x4dbU));
  assert(wrap.due(0x4dcU));

  const auto main = read("src/main.cpp");
  const auto loop = main.substr(main.find("void loop()"));
  assert(loop.find("serviceSystemRestart();") < loop.find("timekeeper.loop1();"));
  assert(loop.find("serviceSystemRestart();") < loop.find("securityRecoveryApOwnsRuntime()"));
  assert(main.find("while(!display.ready()) { serviceSystemRestart();") != std::string::npos);
  const auto server = read("src/core/netserver.cpp");
  const auto handler = server.substr(server.find("void handleIndex(AsyncWebServerRequest * request)"));
  const auto commit = handler.find("commitDeviceFirstBootTransaction(");
  const auto error = handler.find("Could not commit first-boot configuration", commit);
  const auto success = handler.find("Wi-Fi credentials saved. Restarting.", error);
  assert(commit < error && error < success);
  assert(handler.find("return;", error) < success);
  assert(handler.find("scheduleSystemRestart(\"SYSTEM\")", success) > success);
}
