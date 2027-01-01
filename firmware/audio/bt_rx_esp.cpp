// No Audio.h here: the library declares audio_external_pcm() weak, a definition after that
// declaration would be weak too (same reason as pcm_hook.cpp).
#include "audio/bt_rx_esp.h"

#include <driver/i2s_std.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "audio/i2s_underrun.h"
#include "audio/pcm_feed.h"

namespace voxone::audio {
extern I2sUnderrun gI2sUnderrun;  // audioi2s_backend.cpp
}

namespace voxone::audio::btrx {

namespace {

i2s_chan_handle_t gRx = nullptr;
i2s_std_clk_config_t gClk = I2S_STD_CLK_DEFAULT_CONFIG(44100);
PcmFeed* gFeed = nullptr;
bool gStarted = false;
int gError = 0;

portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
core::Route gWant;                        // guarded by gMux
std::atomic<uint32_t> gWantGen{0};
std::atomic<uint32_t> gAckGen{0};
std::atomic<uint32_t> gRxOverflows{0};

// AudioTask only
uint32_t gAppliedGen = 0;
bool gRxOn = false;
uint32_t gRate = 0;
uint32_t gReadErrors = 0;
constexpr size_t kScratchFrames = 512;
int16_t gScratch[kScratchFrames * 2];

bt::StreamView gView;  // published copy, guarded by gMux

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

bool IRAM_ATTR onRxOverflow(i2s_chan_handle_t, i2s_event_data_t*, void*) {
  gRxOverflows.fetch_add(1, std::memory_order_relaxed);
  return false;
}

void applyRoute(bool* flush) {
  core::Route want;
  portENTER_CRITICAL(&gMux);
  want = gWant;
  portEXIT_CRITICAL(&gMux);
  if (gRxOn) {
    i2s_channel_disable(gRx);  // the RX DMA content is dropped with it
    gRxOn = false;
  }
  gRate = 0;
  if (want.on && want.sampleRate != 0) {
    gClk.sample_rate_hz = want.sampleRate;
    if (i2s_channel_reconfig_std_clock(gRx, &gClk) == ESP_OK && i2s_channel_enable(gRx) == ESP_OK) {
      gRxOn = true;
      gRate = want.sampleRate;
    } else {
      ++gReadErrors;
    }
  }
  gFeed->reset(gRate);
  gI2sUnderrun.disarm();
  *flush = true;  // the library drops SamplesBuff (P13); the TX DMA ring plays out, then zeros
  gAppliedGen = want.generation;
  gAckGen.store(want.generation, std::memory_order_release);
}

void publish() {
  const PcmFeedStats& s = gFeed->stats();
  bt::StreamView v;
  v.route = gRxOn;
  v.sampleRate = gRate;
  v.frames = s.outFrames;
  v.starts = s.starts;
  v.gaps = s.gaps;
  v.drops = s.drops;
  v.repeats = s.repeats;
  v.overflowFrames = s.overflowFrames;
  v.rxOverflows = gRxOverflows.load(std::memory_order_relaxed);
  v.readErrors = gReadErrors;
  portENTER_CRITICAL(&gMux);
  gView = v;
  portEXIT_CRITICAL(&gMux);
}

}  // namespace

bool begin(const Pins& pins) {
  if (gStarted) return true;
  if (pins.bclk < 0 || pins.ws < 0 || pins.din < 0) return false;
  auto* ring = static_cast<int16_t*>(heap_caps_malloc(kRingFrames * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM));
  if (ring == nullptr) {
    gError = ESP_ERR_NO_MEM;
    return false;
  }
  static PcmFeed feed(ring, kRingFrames);
  gFeed = &feed;
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_SLAVE);
  cc.dma_desc_num = kDmaDesc;
  cc.dma_frame_num = kDmaFrames;
  esp_err_t e = i2s_new_channel(&cc, nullptr, &gRx);
  if (e == ESP_OK) {
    i2s_std_config_t sc = {};
    sc.clk_cfg = gClk;
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    sc.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    sc.gpio_cfg.bclk = static_cast<gpio_num_t>(pins.bclk);
    sc.gpio_cfg.ws = static_cast<gpio_num_t>(pins.ws);
    sc.gpio_cfg.dout = I2S_GPIO_UNUSED;
    sc.gpio_cfg.din = static_cast<gpio_num_t>(pins.din);
    e = i2s_channel_init_std_mode(gRx, &sc);
  }
  if (e == ESP_OK) {
    i2s_event_callbacks_t cbs = {};
    cbs.on_recv_q_ovf = onRxOverflow;
    e = i2s_channel_register_event_callback(gRx, &cbs, nullptr);
  }
  if (e != ESP_OK) {
    gError = e;
    if (gRx != nullptr) i2s_del_channel(gRx);
    gRx = nullptr;
    return false;
  }
  gStarted = true;
  return true;
}

bool started() { return gStarted; }
int lastError() { return gError; }

void request(const core::Route& r) {
  portENTER_CRITICAL(&gMux);
  gWant = r;
  portEXIT_CRITICAL(&gMux);
  gWantGen.store(r.generation, std::memory_order_release);
  gI2sUnderrun.disarm();  // GEN2-26: the switch starts now; the old source's tail is switch silence
}

bool applied(uint32_t generation) {
  return !gStarted || static_cast<int32_t>(gAckGen.load(std::memory_order_acquire) - generation) >= 0;
}

bt::StreamView stream() {
  bt::StreamView v;
  portENTER_CRITICAL(&gMux);
  v = gView;
  const core::Route want = gWant;
  portEXIT_CRITICAL(&gMux);
  v.applied = applied(want.generation);
  v.route = want.on;
  return v;
}

}  // namespace voxone::audio::btrx

// ESP32-audioI2S P13: AudioTask, only while no decoder exists.
size_t audio_external_pcm(int32_t* buff, size_t maxWords, size_t queuedWords, uint32_t* sampleRate, bool* flush) {
  using namespace voxone::audio::btrx;
  *sampleRate = 0;
  *flush = false;
  if (!gStarted) return 0;
  if (gWantGen.load(std::memory_order_acquire) != gAppliedGen) applyRoute(flush);
  if (!gRxOn) {
    if (*flush) publish();
    return 0;
  }
  const uint32_t now = nowMs();
  for (int i = 0; i < 16; ++i) {  // drain what the RX DMA has, never wait
    size_t got = 0;
    const esp_err_t e = i2s_channel_read(gRx, gScratch, sizeof(gScratch), &got, 0);
    if (got > 0) gFeed->push(gScratch, got / (2 * sizeof(int16_t)), now);
    if (e != ESP_OK) {
      if (e != ESP_ERR_TIMEOUT) ++gReadErrors;
      break;
    }
    if (got < sizeof(gScratch)) break;
  }
  if (gFeed->takeRestart()) voxone::audio::gI2sUnderrun.disarm();  // a pause is not an underrun
  *sampleRate = gRate;
  const size_t words = gFeed->pull(buff, maxWords, queuedWords, now);
  publish();
  return words;
}
