#include "Arduino.h"
#include "options.h"
#include "controls.h"
#include "config.h"
#include "ui_input.h"
#include "ui_state.h"
#include "update_progress.h"
#include "local_input_backend.h"
#include "security_recovery.h"
#include "../hardware/hardware_descriptor.h"
#include "../hardware/runtime_hardware_config.h"
#include "../OneButton/OneButton.h"
#include "../VoxEncoder/VoxEncoder.h"

VoxEncoder encoder = VoxEncoder(
    voxone::hardware::currentHardware().localInput.a,
    voxone::hardware::currentHardware().localInput.b,
    voxone::hardware::currentHardware().localInput.ec11StepsPerDetent);

namespace {
voxone::input::Activation activeLocalInput =
    voxone::input::activationFor(voxone::hardware::RuntimeInput::None);
OneButton localInputButtons[3];
UiInputEvent localInputEvents[] = {
    UiInputEvent::Left, UiInputEvent::Right, UiInputEvent::Ok,
    UiInputEvent::Double, UiInputEvent::Long, UiInputEvent::VeryLong};

void dispatchLocalInputEvent(void* event) {
  dispatchUiInput(*static_cast<UiInputEvent*>(event), 1,
                  activeLocalInput.buttons3 ? UiInputControl::DirectionButtons
                                            : UiInputControl::EncoderGesture);
}

void dispatchDirectionButtonEvent(void* event) {
  dispatchUiInput(*static_cast<UiInputEvent*>(event), 1,
                  UiInputControl::DirectionButtons);
}

void configureDirectionButton(OneButton& button, voxone::hardware::Pin pin,
                              UiInputEvent& event) {
  button.setup(pin, true, true);
  button.attachClick(dispatchDirectionButtonEvent, &event);
  button.setDebounceTicks(50);
  button.setClickTicks(BTN_CLICK_TICKS);
  button.setPressTicks(BTN_PRESS_TICKS);
}

void configureOkButton(OneButton& button, voxone::hardware::Pin pin,
                       bool internalPullup) {
  button.setup(pin, true, internalPullup);
  button.attachClick(dispatchLocalInputEvent, &localInputEvents[2]);
  button.attachDoubleClick(dispatchLocalInputEvent, &localInputEvents[3]);
  button.attachLongPressStart(dispatchLocalInputEvent, &localInputEvents[4]);
  button.attachVeryLongPressStart(dispatchLocalInputEvent,
                                  &localInputEvents[5]);
  button.setDebounceTicks(50);
  button.setClickTicks(BTN_CLICK_TICKS);
  button.setPressTicks(BTN_PRESS_TICKS);
  // The reserved VeryLong event has no CORE action yet.
  button.setVeryLongPressTicks(BTN_PRESS_TICKS * 5);
}
}  // namespace

void IRAM_ATTR readEncoderISR() {
  encoder.readEncoder_ISR();
}

void initControls() {
  const auto& hardware = voxone::hardware::currentHardware();
  const auto selected = voxone::hardware::effectiveRuntimeInput(
      voxone::hardware::runtimeHardwareConfig(), hardware);
  activeLocalInput = voxone::input::activationFor(selected);

  if (activeLocalInput.ec11) {
    encoder.begin();
    encoder.setup(readEncoderISR);
    encoder.setBoundaries(0, 254, true);
    encoder.setAcceleration(config.runtimeSnapshot().encoderAcceleration);
    configureOkButton(localInputButtons[2], hardware.localInput.key,
                      ENC_BUTTON_INTERNALPULLUP);
  }
  if (activeLocalInput.buttons3) {
    configureDirectionButton(localInputButtons[0], hardware.localInput.a,
                             localInputEvents[0]);
    configureDirectionButton(localInputButtons[1], hardware.localInput.b,
                             localInputEvents[1]);
    configureOkButton(localInputButtons[2], hardware.localInput.key, true);
  }
  Serial.printf("##[BOOT]#\tLocal input backend: %s\n",
                voxone::input::backendName(activeLocalInput.backend));
}

void loopControls() {
  if (updateLockActive() || uiState.mode() == UPDATING ||
      uiState.mode() == LOST) {
    if (activeLocalInput.ec11)
      (void)encoder.encoderChanged();
    return;
  }
  if (activeLocalInput.ec11) {
    encoder1Loop();
    if (voxone::security_recovery::runtimeKeyInputReady())
      localInputButtons[2].tick();
  }
  if (activeLocalInput.buttons3) {
    localInputButtons[0].tick();
    localInputButtons[1].tick();
    if (voxone::security_recovery::runtimeKeyInputReady())
      localInputButtons[2].tick();
  }
}

void encoder1Loop() {
  const int8_t encoderDelta = voxone::input::normalizeEc11Delta(
      static_cast<int8_t>(encoder.encoderChanged()),
      voxone::hardware::currentHardware().localInput.reverseDirection);
  if (encoderDelta != 0) {
    const auto key = voxone::hardware::currentHardware().localInput.key;
    const UiInputControl control =
        voxone::hardware::hasPin(key) && digitalRead(key) == LOW
            ? UiInputControl::EncoderGesture
            : UiInputControl::EncoderRotation;
    dispatchUiInput(uiInputEvent(encoderDelta > 0
                                     ? EncoderInput::Clockwise
                                     : EncoderInput::CounterClockwise),
                    encoderDelta, control);
  }
}

void setEncAcceleration(uint16_t acc) {
  config.saveValue(&config.store.encacc, acc);
  if (activeLocalInput.ec11) encoder.setAcceleration(acc);
}
