#include "../src/core/source_catalog.h"

#include <cassert>

int main() {
  const uint8_t minimal = sourceMaskForCapabilities(
      false, false, false, false);
  assert(minimal == sourceBit(SourceId::Web));
  assert(!sourceIncluded(minimal, SourceId::HomeAssistant));
  assert(!sourceIncluded(minimal, SourceId::Dlna));

  const uint8_t full = sourceMaskForCapabilities(true, true, true, true);
  assert(sourceIncluded(full, SourceId::Web));
  assert(sourceIncluded(full, SourceId::Bluetooth));
  assert(sourceIncluded(full, SourceId::HomeAssistant));
  assert(sourceIncluded(full, SourceId::Dlna));
  assert(sourceIncluded(full, SourceId::Local));
  assert(full == (sourceBit(SourceId::Web) |
                  sourceBit(SourceId::Bluetooth) |
                  sourceBit(SourceId::HomeAssistant) |
                  sourceBit(SourceId::Dlna) |
                  sourceBit(SourceId::Local)));
  assert(strcmp(sourceMenuLabel(SourceId::Web), "WEB Radio") == 0);
  assert(strcmp(sourceMenuLabel(SourceId::Bluetooth), "Bluetooth") == 0);
  assert(strcmp(sourceMenuLabel(SourceId::HomeAssistant), "Home Assistant") == 0);
  assert(strcmp(sourceMenuLabel(SourceId::Dlna), "DLNA") == 0);
  assert(strcmp(sourceMenuLabel(SourceId::Local), "Karta SD") == 0);
  assert(strcmp(sourcePlayerIdleLabel(SourceId::Web), "WEB Radio") == 0);
  assert(strcmp(sourcePlayerIdleLabel(SourceId::Bluetooth), "Bluetooth") == 0);
  assert(strcmp(sourcePlayerIdleLabel(SourceId::HomeAssistant), "Home Assistant") == 0);
  assert(strcmp(sourcePlayerIdleLabel(SourceId::Dlna), "Serwer DLNA") == 0);
  assert(strcmp(sourcePlayerIdleLabel(SourceId::Local), "Karta SD") == 0);
  SourceId parsed = SourceId::Web;
  assert(parseSourceId("local", parsed) && parsed == SourceId::Local);
  assert(parseSourceId("sd", parsed) && parsed == SourceId::Local);
  parsed = SourceId::Dlna;
  assert(!parseSourceId("aux", parsed) && parsed == SourceId::Dlna);
  assert(!parseSourceId("spdif", parsed) && parsed == SourceId::Dlna);
  static_assert(static_cast<uint8_t>(SourceId::Dlna) == 3 &&
                    static_cast<uint8_t>(SourceId::Local) == 5,
                "persisted source identities must not be renumbered");
  static_assert(!sourceIdAssigned(kRetiredSourceId),
                "retired source identity 4 must stay unassigned");
  assert((full & sourceBit(static_cast<SourceId>(kRetiredSourceId))) == 0);
}
