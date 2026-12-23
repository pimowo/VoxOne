#ifndef VOXONE_BT_AUDIO_INPUT_H
#define VOXONE_BT_AUDIO_INPUT_H

#include "options.h"

#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE && VOXONE_BT_I2S_RX_ENABLED

#include <atomic>
#include <stdint.h>
#include <freertos/semphr.h>

#include "bt_audio_retry_state.h"
#include "bt_link_protocol.h"

class BtAudioInput {
 public:
  void begin();
  void loop(const BtLinkState& link, bool bluetoothSelected,
            uint32_t radioRate, uint32_t nowMs,
            bool localMediaActive = false);
  bool radioOutputReady() const { return radioReady_.load(); }
  bool bluetoothOutputActive() const { return routeEnabled_.load(); }
  bool blockForUpdate();
  bool acquirePlayerOutput();

 private:
  struct Stats {
    uint64_t bytesReceived = 0;
    uint32_t blocksReceived = 0;
    uint32_t readTimeouts = 0;
    uint32_t readErrors = 0;
    uint64_t bytesTransmitted = 0;
    uint32_t blocksTransmitted = 0;
    uint32_t writeErrors = 0;
    uint32_t shortWrites = 0;
    uint32_t writeRetries = 0;
    uint64_t droppedBytes = 0;
    uint32_t lastDataMs = 0;
    uint16_t peak16 = 0;
  };

  static void readTask(void* context);
  void readContinuously();
  bool installRx();
  bool start(uint32_t rate, uint32_t nowMs);
  bool stop();
  void route(bool bluetoothSelected, bool physicalStreamStarted,
             uint32_t radioRate, bool localMediaActive);
  bool physicalStreamStarted(uint32_t nowMs) const;
  void clearPhysicalStream();
  void recordRetryFailure(uint32_t nowMs);

  bool active_ = false;
  bool cleanupErrorReported_ = false;
  bool routeErrorReported_ = false;
  bool retryLimitReported_ = false;
  bool taskExitPending_ = false;
  std::atomic<uint32_t> sampleRate_{0};
  uint32_t lastReportMs_ = 0;
  uint64_t lastReportBytes_ = 0;
  uint64_t lastReportTxBytes_ = 0;
  uint32_t outputRate_ = 0;
  bool bluetoothSelected_ = false;
  std::atomic<bool> routeEnabled_{false};
  std::atomic<bool> radioReady_{true};
  std::atomic<bool> stopRequested_{false};
  std::atomic<bool> taskRunning_{false};
  std::atomic<bool> driverInstalled_{false};
  std::atomic<int> readError_{0};
  std::atomic<bool> pcmSeen_{false};
  std::atomic<uint32_t> lastPcmMs_{0};
  BtAudioRetryState retryState_{};
  StaticSemaphore_t taskStoppedStorage_{};
  SemaphoreHandle_t taskStopped_ = nullptr;
  portMUX_TYPE statsMux_ = portMUX_INITIALIZER_UNLOCKED;
  Stats stats_{};
};

extern BtAudioInput btAudioInput;

#endif
#endif
