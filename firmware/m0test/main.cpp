// M0 display tester (VOX-GEN2-20, M5a): NOT a product image and not in the GEN2 product catalog.
// ESP32-S3 DevKit N16R8 (M0 bench) + SSD1322 256x64 on the shared DevKit SPI pins (SCK 12,
// MOSI 11, CS 10, DC 9, RST not wired: gen1-r11c-hw07 profiles/m0.h). Runs the same UI Core and
// GRAY256x64 presentation as the product code, fed by the synthetic DemoFeed (marked TEST on
// every screen; no radio, no Wi-Fi, no storage writes). A tour cycles BOOT, PLAYER, GŁOŚNOŚĆ,
// STACJA, ŹRÓDŁA and a test card (16 grey levels, edge lines for the column offset). The USB
// console takes:
//   VXUI1 <rotl|rotr|click|double|long|pclick|pdouble|plong>  logical actions (tour stops)
//   VXUI1 state|stats|snap|invalidate|ghost|tour on|tour off|card on|card off
//   VXUI1 contrast <0-255>|invert on|invert off
#include <Arduino.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "app/version.h"
#include "drivers/ssd1322.h"
#include "ui/canvas.h"
#include "ui/demo_feed.h"
#include "ui/renderers.h"
#include "ui/ui_core.h"

namespace {

using namespace voxone;

constexpr uint32_t kFramePeriodMs = 33;
constexpr uint32_t kStatusPeriodMs = 10000;
constexpr uint32_t kBootSplashMs = 2500;  // tester only: the logo stays readable for the check

const Ssd1322Pins kPins{12, 11, 10, 9, -1, 8000000};
Ssd1322 gPanel(kPins);
uint8_t gFrame[Ssd1322::kWidth * Ssd1322::kHeight / 2];
ui::Gray4Canvas gCanvas(Ssd1322::kWidth, Ssd1322::kHeight, gFrame);
ui::GrayRenderer gRenderer(gCanvas);
ui::DemoFeed gFeed;
ui::UiCore gUi(gFeed);

bool gBooted = false;
bool gTour = true;
bool gCard = false;
uint32_t gTourStartMs = 0;
size_t gTourStep = 0;
uint32_t gNextFrameMs = 0;
uint32_t gNextStatusMs = 0;

struct Stats {
  uint32_t frames = 0, sent = 0, rects = 0;
  uint32_t renderUsMax = 0, flushUsMax = 0;
  uint64_t busyUs = 0;
  uint32_t windowFrames = 0, windowStartMs = 0;
} gStats;

// Tour: (time from the tour start, action or a special step). Kept short; repeats.
struct Step {
  uint32_t atMs;
  const char* what;
};
constexpr Step kTour[] = {
    {0, "boot"},       {kBootSplashMs, "bootdone"}, {12000, "rotr"},     {12400, "rotr"},   {12800, "rotr"},
    {15000, "click"},  {17000, "click"},           {19000, "long"},     {21000, "long"},   {23000, "rotr"},
    {24500, "rotr"},   {26000, "rotr"},            {28000, "pclick"},   {30000, "double"}, {35000, "pclick"},
    {37000, "card"},   {45000, "nocard"},          {47000, "restart"},
};

void drawCard() {
  using ui::Rect;
  gCanvas.resetClip();
  gCanvas.fill(Rect{0, 0, 256, 64}, 0);
  for (int l = 0; l < 16; ++l) gCanvas.fill(Rect{l * 16, 0, 16, 40}, static_cast<uint8_t>(l));
  char d[4];
  for (int l = 0; l < 16; ++l) {
    std::snprintf(d, sizeof(d), "%X", l);
    gCanvas.text(ui::assets::kR10, l * 16 + 5, 51, d, 15);
  }
  // Edge lines: all four must be visible (column offset, no clipping).
  gCanvas.fill(Rect{0, 0, 256, 1}, 15);
  gCanvas.fill(Rect{0, 63, 256, 1}, 15);
  gCanvas.fill(Rect{0, 0, 1, 64}, 15);
  gCanvas.fill(Rect{255, 0, 1, 64}, 15);
  gCanvas.text(ui::assets::kR10, 4, 62, "TEST: 16 poziomów szarości, krawędzie", 9);
  gCanvas.markDirty(Rect{0, 0, 256, 64});
}

void flush() {
  const uint32_t t0 = micros();
  for (const ui::Rect& r : gCanvas.dirty()) {
    gPanel.flush(gFrame, r.x, r.y, r.w, r.h);
    ++gStats.rects;
  }
  if (!gCanvas.dirty().empty()) ++gStats.sent;
  gCanvas.clearDirty();
  const uint32_t us = micros() - t0;
  if (us > gStats.flushUsMax) gStats.flushUsMax = us;
  gStats.busyUs += us;
}

void frame(uint32_t now) {
  const uint32_t t0 = micros();
  const ui::UiInput in = gFeed.input(now);
  gUi.tick(in, now);
  if (!gCard) gRenderer.render(gUi.view(in, now));  // the test card stays as drawn
  const uint32_t us = micros() - t0;
  if (us > gStats.renderUsMax) gStats.renderUsMax = us;
  gStats.busyUs += us;
  ++gStats.frames;
  ++gStats.windowFrames;
  flush();
}

void printLine(const char* s) { Serial.printf("%s\r\n", s); }

void uiStat(uint32_t now) {
  const uint32_t win = now - gStats.windowStartMs;
  const ui::RenderStats& rs = gRenderer.stats();
  Serial.printf("UISTAT tester=m0 demo=1 screen=%s card=%d tour=%d frames=%lu fps_x10=%lu cpu_permille=%lu "
                "render_us_max=%lu flush_us_max=%lu sent=%lu rects=%lu spi_bytes=%lu regions=%lu full=%lu "
                "ignored=%lu loop_stack_free=%lu heap_free=%lu heap_min=%lu window_ms=%lu\r\n",
                ui::screenId(gUi.screen()), gCard ? 1 : 0, gTour ? 1 : 0, static_cast<unsigned long>(gStats.frames),
                static_cast<unsigned long>(win ? gStats.windowFrames * 10000ull / win : 0),
                static_cast<unsigned long>(win ? gStats.busyUs / win : 0),
                static_cast<unsigned long>(gStats.renderUsMax), static_cast<unsigned long>(gStats.flushUsMax),
                static_cast<unsigned long>(gStats.sent), static_cast<unsigned long>(gStats.rects),
                static_cast<unsigned long>(gPanel.bytesSent()), static_cast<unsigned long>(rs.regionsDrawn),
                static_cast<unsigned long>(rs.fullRedraws), static_cast<unsigned long>(gUi.ignored()),
                static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)),
                static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned long>(win));
  gStats.renderUsMax = gStats.flushUsMax = 0;
  gStats.busyUs = 0;
  gStats.windowFrames = 0;
  gStats.windowStartMs = now;
}

void setCard(bool on) {
  gCard = on;
  if (on) {
    drawCard();
  } else {
    gRenderer.invalidate();
  }
}

void tourStep(const char* what, uint32_t now) {
  ui::Action a;
  if (std::strcmp(what, "boot") == 0) {
    gUi.begin(now);
    gBooted = false;
  } else if (std::strcmp(what, "bootdone") == 0) {
    gUi.bootDone(now);
    gBooted = true;
  } else if (std::strcmp(what, "card") == 0) {
    setCard(true);
  } else if (std::strcmp(what, "nocard") == 0) {
    setCard(false);
  } else if (ui::parseAction(what, a)) {
    gUi.handle(a, gFeed.input(now), now);
  }
  Serial.printf("UI tour step=%s screen=%s\r\n", what, ui::screenId(gUi.screen()));
}

void tour(uint32_t now) {
  if (!gTour) return;
  const uint32_t t = now - gTourStartMs;
  while (gTourStep < sizeof(kTour) / sizeof(kTour[0]) && t >= kTour[gTourStep].atMs) {
    const char* what = kTour[gTourStep].what;
    ++gTourStep;
    if (std::strcmp(what, "restart") == 0) {
      gTourStartMs = now;
      gTourStep = 0;
      return;
    }
    tourStep(what, now);
  }
}

void snap() {
  static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const size_t total = sizeof(gFrame);
  Serial.printf("UI snap begin w=256 h=64 bpp=4 bytes=%u fnv=%016llx screen=%s\r\n", static_cast<unsigned>(total),
                static_cast<unsigned long long>(gCanvas.hash()), gCard ? "card" : ui::screenId(gUi.screen()));
  char out[4096 + 16];
  for (size_t off = 0; off < total; off += 3072) {
    const size_t n = total - off < 3072 ? total - off : 3072;
    size_t o = 0;
    std::memcpy(out, "UI snap ", 8);
    o = 8;
    for (size_t i = 0; i < n; i += 3) {
      const uint32_t v = (gFrame[off + i] << 16) | (i + 1 < n ? gFrame[off + i + 1] << 8 : 0) |
                         (i + 2 < n ? gFrame[off + i + 2] : 0);
      out[o++] = kB64[(v >> 18) & 63];
      out[o++] = kB64[(v >> 12) & 63];
      out[o++] = i + 1 < n ? kB64[(v >> 6) & 63] : '=';
      out[o++] = i + 2 < n ? kB64[v & 63] : '=';
    }
    out[o++] = '\r';
    out[o++] = '\n';
    Serial.write(reinterpret_cast<const uint8_t*>(out), o);
  }
  printLine("UI snap end");
}

void command(const std::string& line, uint32_t now) {
  if (line.rfind("VXUI1 ", 0) != 0) {
    printLine("UI result=error code=unknown_command");
    return;
  }
  const std::string arg = line.substr(6);
  ui::Action a;
  if (arg == "state") {
    const std::string t = gUi.view(gFeed.input(now), now).toText();
    size_t s = 0;
    while (s < t.size()) {
      const size_t e = t.find('\n', s);
      Serial.printf("UI view %s\r\n", t.substr(s, e - s).c_str());
      if (e == std::string::npos) break;
      s = e + 1;
    }
  } else if (arg == "stats") {
    uiStat(now);
  } else if (arg == "snap") {
    snap();
  } else if (arg == "invalidate") {
    gRenderer.invalidate();
    printLine("UI result=ok cmd=invalidate");
  } else if (arg == "ghost") {  // white frame on the glass, then a full redraw: no remnants may stay
    gCanvas.resetClip();
    gCanvas.fill(ui::Rect{0, 0, 256, 64}, 15);
    gCanvas.markDirty(ui::Rect{0, 0, 256, 64});
    flush();
    delay(300);
    gRenderer.invalidate();
    if (gCard) drawCard();
    printLine("UI result=ok cmd=ghost");
  } else if (arg == "tour on" || arg == "tour off") {
    gTour = arg == "tour on";
    gTourStartMs = now;
    gTourStep = 0;
    printLine(gTour ? "UI result=ok cmd=tour on" : "UI result=ok cmd=tour off");
  } else if (arg == "card on" || arg == "card off") {
    setCard(arg == "card on");
    printLine(gCard ? "UI result=ok cmd=card on" : "UI result=ok cmd=card off");
  } else if (arg.rfind("contrast ", 0) == 0) {
    const long v = std::strtol(arg.c_str() + 9, nullptr, 10);
    if (v < 0 || v > 255) {
      printLine("UI result=error code=bad_value");
      return;
    }
    gPanel.setContrast(static_cast<uint8_t>(v));
    Serial.printf("UI result=ok cmd=contrast value=%ld\r\n", v);
  } else if (arg == "invert on" || arg == "invert off") {
    gPanel.setInverted(arg == "invert on");
    printLine("UI result=ok cmd=invert");
  } else if (ui::parseAction(arg.c_str(), a)) {
    gTour = false;
    gCard = false;
    if (!gBooted) {
      gUi.bootDone(now);
      gBooted = true;
    }
    const uint32_t ign = gUi.ignored();
    gUi.handle(a, gFeed.input(now), now);
    Serial.printf("UI result=ok action=%s screen=%s handled=%d\r\n", ui::actionId(a), ui::screenId(gUi.screen()),
                  gUi.ignored() == ign ? 1 : 0);
  } else {
    printLine("UI result=error code=bad_action");
  }
}

std::string gLine;

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.printf("\r\nBOOT VoxOne M0 display tester (TEST, not a product image) fw=%s build=%s\r\n",
                voxone::kFirmwareVersion, voxone::kBuildId);
  gPanel.begin();
  const uint32_t now = millis();
  gUi.begin(now);
  gRenderer.render(gUi.view(gFeed.input(now), now));
  flush();
  Serial.printf("PANEL ssd1322 256x64 gray16 spi_hz=%lu sck=%d mosi=%d cs=%d dc=%d rst=%d column_offset=28\r\n",
                static_cast<unsigned long>(kPins.spiHz), kPins.sck, kPins.mosi, kPins.cs, kPins.dc, kPins.rst);
  enableLoopWDT();
  gTourStartMs = now;
  gNextFrameMs = now;
  gNextStatusMs = now + kStatusPeriodMs;
  gStats.windowStartMs = now;
  Serial.printf("READY tester=m0 demo=1 fw=%s build=%s\r\n", voxone::kFirmwareVersion, voxone::kBuildId);
}

void loop() {
  const uint32_t now = millis();
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c == '\n') {
      while (!gLine.empty() && (gLine.back() == '\r' || gLine.back() == ' ')) gLine.pop_back();
      if (!gLine.empty()) command(gLine, now);
      gLine.clear();
    } else if (gLine.size() < 64) {
      gLine += static_cast<char>(c);
    }
  }
  tour(now);
  if (static_cast<int32_t>(now - gNextFrameMs) >= 0) {
    frame(now);
    gNextFrameMs += kFramePeriodMs;
    if (static_cast<int32_t>(now - gNextFrameMs) > 0) gNextFrameMs = now + kFramePeriodMs;
  }
  if (static_cast<int32_t>(now - gNextStatusMs) >= 0) {
    uiStat(now);
    gNextStatusMs += kStatusPeriodMs;
  }
  delay(2);
}
