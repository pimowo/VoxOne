#include "../src/core/return_player_timeout.h"
#include "../src/core/ui_timeout_config.h"

#include <cassert>

int main() {
  UiTimeoutSettings settings{};
  const uint8_t legacy[] = {1, 21, 31};
  assert(decodeUiTimeoutRecord(legacy, sizeof(legacy), settings));
  assert(settings.stationListSeconds == 21 &&
         settings.btTransportSeconds == 31 && settings.menuSeconds == 10);
  const uint8_t current[] = {2, 22, 32, 42};
  assert(decodeUiTimeoutRecord(current, sizeof(current), settings));
  assert(settings.stationListSeconds == 22 &&
         settings.btTransportSeconds == 32 && settings.menuSeconds == 42);
  const uint8_t invalid[] = {2, 22, 32, 121};
  assert(!decodeUiTimeoutRecord(invalid, sizeof(invalid), settings));
  settings = {};
  assert(settings.menuSeconds == 10);
  assert(settings.stationListSeconds == 10);
  assert(settings.btTransportSeconds == 10);

  ReturnPlayerTimeout menuTimer;
  menuTimer.armForMode(1000, settings.menuSeconds, MENU);
  assert(!menuTimer.poll(10999, MENU));
  menuTimer.armForMode(9000, settings.menuSeconds, MENU);  // gesture
  assert(!menuTimer.poll(11000, MENU));
  assert(menuTimer.poll(19000, MENU));
  settings.menuSeconds = 0;
  menuTimer.armForMode(1000, settings.menuSeconds, MENU);
  assert(!menuTimer.poll(100000, MENU));
  settings.menuSeconds = 20;
  menuTimer.armForMode(1000, settings.menuSeconds, MENU);
  assert(!menuTimer.poll(20999, MENU));
  assert(menuTimer.poll(21000, MENU));

  ReturnPlayerTimeout timer;
  timer.armForMode(1000, settings.stationListSeconds, STATIONS);
  assert(!timer.poll(10999, STATIONS));
  assert(timer.poll(11000, STATIONS));
  assert(!timer.poll(11001, STATIONS));

  // A local action restarts the idle period from that action.
  timer.armForMode(1000, settings.stationListSeconds, STATIONS);
  timer.armForMode(9000, settings.stationListSeconds, STATIONS);
  assert(!timer.poll(11000, STATIONS));
  assert(timer.poll(19000, STATIONS));

  settings.stationListSeconds = 0;
  timer.armForMode(1000, settings.stationListSeconds, STATIONS);
  assert(!timer.poll(100000, STATIONS));

  timer.armForMode(1000, settings.btTransportSeconds, BT_TRANSPORT);
  assert(!timer.poll(10999, BT_TRANSPORT));
  assert(timer.poll(11000, BT_TRANSPORT));
  // Both rotation and click use the same idle reset request in BT TRANSPORT.
  timer.armForMode(1000, settings.btTransportSeconds, BT_TRANSPORT);
  timer.armForMode(5000, settings.btTransportSeconds, BT_TRANSPORT);  // rotation
  assert(!timer.poll(11000, BT_TRANSPORT));
  timer.armForMode(10000, settings.btTransportSeconds, BT_TRANSPORT);  // click
  assert(!timer.poll(19000, BT_TRANSPORT));
  assert(timer.poll(20000, BT_TRANSPORT));

  settings.btTransportSeconds = 0;
  timer.armForMode(1000, settings.btTransportSeconds, BT_TRANSPORT);
  assert(!timer.poll(100000, BT_TRANSPORT));
  assert(settings.stationListSeconds == 0 && settings.btTransportSeconds == 0);

  // Leaving a mode cancels its pending return, including across millis wrap.
  timer.armForMode(1000, 20, BT_TRANSPORT);
  assert(!timer.poll(2000, PLAYER));
  assert(!timer.poll(22000, BT_TRANSPORT));
  timer.armForMode(0xFFFFFFF0UL, 10, STATIONS);
  assert(!timer.poll(0x000026FFUL, STATIONS));
  assert(timer.poll(0x00002700UL, STATIONS));

  uint8_t parsed = 255;
  assert(parseUiTimeout("0", parsed) && parsed == 0);
  assert(parseUiTimeout("120", parsed) && parsed == 120);
  assert(!parseUiTimeout("121", parsed));
  assert(!parseUiTimeout("-1", parsed));
  assert(!parseUiTimeout("1.5", parsed));
  assert(!parseUiTimeout("", parsed));
  assert(!parseUiTimeout("999999999999", parsed));
}
