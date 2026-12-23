#include "power_manager.h"

#include <Arduino.h>
#include <string.h>

#include "options.h"
#include "config.h"
#include "display.h"
#include "player.h"
#include "source_manager.h"
#include "folder_playback_runtime.h"
#include "bt_link.h"
#include "ui_input.h"
#include "ui_state.h"
#include "update_progress.h"
#include "../hardware/hardware_descriptor.h"

namespace {
bool powerButtonPressed() {
  const auto pin = voxone::hardware::currentHardware().power.button;
  return voxone::hardware::hasPin(pin) && digitalRead(pin) == LOW;
}

void setPowerRelay(bool enabled) {
  const auto pin = voxone::hardware::currentHardware().power.relay;
  if (voxone::hardware::hasPin(pin))
    digitalWrite(pin, enabled ? HIGH : LOW);
}

}  // namespace

PowerManager powerManager;

void PowerManager::begin() {
  const auto& pins = voxone::hardware::currentHardware().power;
  if (voxone::hardware::hasPin(pins.relay)) {
    pinMode(pins.relay, OUTPUT);
    setPowerRelay(true);
  }
  if (voxone::hardware::hasPin(pins.button))
    pinMode(pins.button, INPUT_PULLUP);
  button_.reset(powerButtonPressed(), millis());
}

void PowerManager::loop() {
  if (wakeRequested_.exchange(false, std::memory_order_acq_rel) && standby() &&
      !updateLockActive())
    wakeup();
  const uint32_t nowMs = millis();
  if (voxone::hardware::hasPin(
          voxone::hardware::currentHardware().power.button)) {
    const bool pressed = powerButtonPressed();
#if defined(VOXONE_PROFILE_S0) && VOXONE_PROFILE_S0
    if (standby()) {
      if (!updateLockActive() && standbyWake_.update(pressed, nowMs)) {
        Serial.printf("##[POWER]# wake GPIO%d stable press\n",
                      voxone::hardware::currentHardware().power.button);
        wakeup();
        wakeReleasePending_ = true;
      }
      return;
    }
    if (wakeReleasePending_) {
      // The wake hold must not become a second click after release.
      button_.reset(pressed, nowMs);
      if (!pressed) wakeReleasePending_ = false;
      return;
    }
#endif
    const auto event = button_.update(pressed, nowMs);
    if (!updateLockActive() && !shutdownNotice_) {
      if (event == voxone::power::ButtonEvent::BUTTON_CLICK)
        dispatchPowerInput(UiInputEvent::Ok);
      else if (event == voxone::power::ButtonEvent::BUTTON_DOUBLE_CLICK)
        dispatchPowerInput(UiInputEvent::Double);
      else if (event == voxone::power::ButtonEvent::BUTTON_LONG_PRESS)
        dispatchPowerInput(UiInputEvent::Long);
    }
  }

  if (shutdownNotice_ && display.shutdownSequenceComplete()) {
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
    if (btStandbyOutcome_ == BtStandbyOutcome::Pending) {
      const BtLinkState bt = btLink.state();
      if (bt.controlRequest != btStandbyPreviousRequest_ &&
          !bt.controlPending) {
        btStandbyOutcome_ = strcmp(bt.controlResult, "DISCONNECTED") == 0
            ? BtStandbyOutcome::Confirmed : BtStandbyOutcome::Unavailable;
      } else if (static_cast<uint32_t>(nowMs - btStandbyStartedMs_) < 5000U) {
        return;
      } else btStandbyOutcome_ = BtStandbyOutcome::Timeout;
    }
#endif
    enterStandby();
  }
}

void PowerManager::beginShutdown() {
  if (standby() || shutdownNotice_) return;
  shutdownNotice_ = true;
  sourceManagerDiscardPendingRequests();
  player.stopForShutdown();
  btStandbyOutcome_ = BtStandbyOutcome::NotRequired;
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  if (btRuntime.available()) {
    const BtLinkState bt = btLink.state();
    btStandbyPreviousRequest_ = bt.controlRequest;
    btStandbyStartedMs_ = millis();
    btStandbyOutcome_ = btLink.standby()
        ? BtStandbyOutcome::Pending : BtStandbyOutcome::Unavailable;
  }
#endif
  transitionUiMode(SHUTTING_DOWN);
  display.beginShutdownSequence();
  if (!config.persistV7())
    Serial.println("##[WARN]# POWER config persistence failed");
}

void PowerManager::enterStandby() {
  standby_.store(true, std::memory_order_release);
  shutdownNotice_ = false;
  player.setMuted(true);
  const PowerMode mode = static_cast<PowerMode>(
      config.runtimeSnapshot().powerMode);
  if (mode == MODE_HARD_POWER) setPowerRelay(false);
#if defined(VOXONE_PROFILE_S0) && VOXONE_PROFILE_S0
  button_.reset(powerButtonPressed(), millis());
  standbyWake_.reset(millis());
  wakeReleasePending_ = false;
#endif
  Serial.printf("##[POWER]# standby mode=%s relay=%d\n",
                voxone::power_mode::apiName(mode),
                voxone::hardware::currentHardware().power.relay);
  Serial.printf("##[POWER]# BT standby result=%u\n",
                static_cast<unsigned>(btStandbyOutcome()));
}

bool PowerManager::requestWake() {
  if (!standby() || updateLockActive()) return false;
  wakeRequested_.store(true, std::memory_order_release);
  return true;
}

void PowerManager::wakeup() {
  if (!standby() && !shutdownNotice_) return;
  wakeRequested_.store(false, std::memory_order_release);
  if (shutdownNotice_) shutdownNotice_ = false;
  display.cancelShutdownSequence();
  setPowerRelay(true);
  config.setDspOn(true, false);
  config.clearSessionRadioSelection();
  const StartupSourceChoice sourceChoice = config.startupSource();
  const bool invalidStartupSource =
      !sourceChoice.valid || !sourceManagerSourceAvailable(sourceChoice.source);
  voxone::folder_playback::resetSessionForWake();
  sourceManagerResetForStartup();
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  if (btRuntime.available() && !btLink.wake())
    Serial.println("##[WARN]# BT wake request not accepted");
#endif
  const uint8_t startupVolume = config.applyConfiguredStartupVolume();
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  sourceManagerApplyConfiguredBluetoothVolume();
#endif
  player.setMuted(false);
  player.resumeAfterShutdown();
  standby_.store(false, std::memory_order_release);
  if (config.startupVolumeInvalid())
    player.setError("Nieprawidlowa glosnosc startowa");
  else if (invalidStartupSource)
    player.setError("Nieprawidlowe zrodlo startowe");
  transitionUiMode(PLAYER);
#if defined(VOXONE_PROFILE_S0) && VOXONE_PROFILE_S0
  button_.reset(powerButtonPressed(), millis());
  wakeReleasePending_ = powerButtonPressed();
#endif
  Serial.printf("##[POWER]# awake startupVolume=%u\n",
                static_cast<unsigned>(startupVolume));
}
