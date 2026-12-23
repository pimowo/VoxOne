#ifndef VOXONE_BT_BOND_CLEAR_PROTOCOL_H
#define VOXONE_BT_BOND_CLEAR_PROTOCOL_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace voxone { namespace bt_bond_clear {

class Transport {
 public:
  virtual ~Transport() {}
  virtual void send(const char* line) = 0;
  virtual int read() = 0;
  virtual uint32_t nowMs() = 0;
  virtual void idle() = 0;
};

enum class Result : uint8_t {
  Confirmed, NoCompatibleModule, Rejected, TimedOut
};

inline Result run(Transport& transport, uint32_t request, uint32_t timeoutMs) {
  if (request == 0) return Result::Rejected;
  transport.send("GET_STATUS");
  const uint32_t started = transport.nowMs();
  uint32_t epoch = 0, generation = 0;
  bool statusOpen = false, capability = false, requested = false;
  char line[160]{};
  size_t used = 0;
  while (static_cast<uint32_t>(transport.nowMs() - started) < timeoutMs) {
    const int incoming = transport.read();
    if (incoming < 0) { transport.idle(); continue; }
    if (incoming == '\r') continue;
    if (incoming != '\n') {
      if (incoming < 0x20 || used + 1 >= sizeof(line)) used = 0;
      else line[used++] = static_cast<char>(incoming);
      continue;
    }
    line[used] = '\0';
    used = 0;
    if (!requested && strcmp(line, "STATUS_BEGIN") == 0) {
      statusOpen = true;
      capability = false;
      epoch = generation = 0;
    } else if (statusOpen && strncmp(line, "CAPS ", 5) == 0) {
      const char* caps = line + 5;
      const char* token = strstr(caps, "BT_CTRL_1");
      capability = token != nullptr &&
          (token == caps || token[-1] == ' ') &&
          (token[9] == '\0' || token[9] == ' ');
    } else if (statusOpen && strncmp(line, "BT_SESSION ", 11) == 0) {
      unsigned long parsedEpoch = 0, parsedGeneration = 0;
      char extra = 0;
      if (sscanf(line + 11, "%lu %lu %c", &parsedEpoch,
                 &parsedGeneration, &extra) == 2 &&
          parsedEpoch <= UINT32_MAX && parsedGeneration <= UINT32_MAX) {
        epoch = static_cast<uint32_t>(parsedEpoch);
        generation = static_cast<uint32_t>(parsedGeneration);
      }
    } else if (statusOpen && strcmp(line, "STATUS_END") == 0) {
      statusOpen = false;
      if (!capability || epoch == 0) return Result::NoCompatibleModule;
      char command[80];
      snprintf(command, sizeof(command), "CLEAR_BONDS_REQ %lu %lu %lu",
               static_cast<unsigned long>(epoch),
               static_cast<unsigned long>(generation),
               static_cast<unsigned long>(request));
      transport.send(command);
      requested = true;
    } else if (requested && strncmp(line, "BT_RESULT ", 10) == 0) {
      unsigned long gotEpoch = 0, gotGeneration = 0, gotRequest = 0;
      char outcome[32]{};
      if (sscanf(line + 10, "%lu %lu %lu %31s", &gotEpoch,
                 &gotGeneration, &gotRequest, outcome) != 4 ||
          gotEpoch != epoch || gotGeneration != generation ||
          gotRequest != request) continue;
      if (strcmp(outcome, "BONDS_CLEARED") == 0) return Result::Confirmed;
      if (strcmp(outcome, "REJECTED") == 0 ||
          strcmp(outcome, "BONDS_ERROR") == 0 ||
          strcmp(outcome, "STALE_SESSION") == 0 ||
          strcmp(outcome, "TIMEOUT") == 0) return Result::Rejected;
    }
  }
  return requested ? Result::TimedOut : Result::NoCompatibleModule;
}

} }
#endif
