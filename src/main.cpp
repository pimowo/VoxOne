#include "Arduino.h"
#include "core/options.h"
#include "core/config.h"
#include "core/config_restore.h"
#include "core/first_boot_transaction_runtime.h"
#include "core/serialcli.h"
#include "core/player.h"
#include "core/display.h"
#include "core/display_scroll.h"
#include "core/network.h"
#include "core/netserver.h"
#include "core/controls.h"
#include "core/optionschecker.h"
#include "core/timekeeper.h"
#include "core/bt_link.h"
#include "core/bt_audio_input.h"
#include "core/bt_manager.h"
#include "core/source_manager.h"
#include "core/dac_mute.h"
#include "core/system_operation_state.h"
#include "core/diagnostics.h"
#include "core/dsp_build_config.h"
#if VOXONE_INCLUDE_DSP
#include "core/dsp_runtime.h"
#endif
#include "core/dlna_menu_controller.h"
#include "core/sd_card.h"
#include "core/ui_state.h"
#include "core/ui_menu.h"
#include "core/ota_boot_runtime.h"
#include "core/security_recovery.h"
#include "core/factory_reset.h"
#include "core/power_manager.h"
#include "hardware/runtime_hardware_config.h"
#include "displays/display_backend_selection.h"
#include <esp_heap_caps.h>
#include <esp_timer.h>

#if USE_OTA
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
#include <NetworkUdp.h>
#else
#include <WiFiUdp.h>
#endif
#include <ArduinoOTA.h>
#endif

#if DSP_HSPI
SPIClass  SPI2(HSPI);
#endif

namespace {
constexpr uint32_t kEnduranceReportIntervalMs = 60000;
uint32_t enduranceLastReportMs = 0;
uint32_t enduranceMaximumLoopUs = 0;

void serviceSourceManagerUiEvents() {
  SourceManagerEvent event;
  while (sourceManagerTakeEvent(event)) {
    if (event.type == SourceManagerEventType::EVENT_SOURCE_CHANGED &&
        uiMenu.visible() && uiMenu.menuId() == voxone::ui_menu::MenuId::SOURCE)
      uiMenu.refreshSourcesPreservingSelection(sourceManagerSourceMask(),
                                               sourceManagerActiveSource());
    if (event.type == SourceManagerEventType::EVENT_SOURCE_CHANGED &&
        event.source != SourceId::Bluetooth &&
        uiState.mode() == BT_TRANSPORT)
      transitionUiMode(PLAYER);
  }
}

void reportEnduranceHealth(uint32_t nowMs) {
  if (nowMs - enduranceLastReportMs < kEnduranceReportIntervalMs) return;

  constexpr uint32_t internalCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  constexpr uint32_t psramCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  const uint32_t psramTotal = ESP.getPsramSize();
  const uint32_t psramFree = psramTotal ? heap_caps_get_free_size(psramCaps) : 0;
  const uint32_t psramMinimum =
      psramTotal ? heap_caps_get_minimum_free_size(psramCaps) : 0;
  const bool wifiConnected = network.status == CONNECTED;
  const TaskHandle_t asyncTcpTask = xTaskGetHandle("async_tcp");
  const uint32_t asyncTcpStackHwm = asyncTcpTask
      ? uxTaskGetStackHighWaterMark(asyncTcpTask) : 0;

  Serial.printf(
      "##[ENDURANCE]# uptime=%llu heap=%lu minHeap=%lu largestHeap=%lu "
      "psram=%lu minPsram=%lu loopMaxUs=%lu loopStackHwm=%lu "
      "displayStackHwm=%lu audioTaskStackHwm=%lu connectTaskStackHwm=%lu "
      "asyncTcpStackHwm=%lu audioBuffer=%lu playerRunning=%u wifi=%u rssi=%d\n",
      static_cast<unsigned long long>(esp_timer_get_time() / 1000000LL),
      static_cast<unsigned long>(heap_caps_get_free_size(internalCaps)),
      static_cast<unsigned long>(heap_caps_get_minimum_free_size(internalCaps)),
      static_cast<unsigned long>(heap_caps_get_largest_free_block(internalCaps)),
      static_cast<unsigned long>(psramFree),
      static_cast<unsigned long>(psramMinimum),
      static_cast<unsigned long>(enduranceMaximumLoopUs),
      static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)),
      static_cast<unsigned long>(displayTaskStackHighWaterMark()),
      static_cast<unsigned long>(player.audioTaskStackHighWaterMark()),
      static_cast<unsigned long>(player.connectTaskStackHighWaterMark()),
      static_cast<unsigned long>(asyncTcpStackHwm),
      static_cast<unsigned long>(player.inBufferFilled()),
      player.isRunning() ? 1U : 0U, wifiConnected ? 1U : 0U,
      wifiConnected ? WiFi.RSSI() : -127);

  enduranceMaximumLoopUs = 0;
  enduranceLastReportMs = nowMs;
}

bool bootConfigurationReady(
    voxone::hardware::RuntimeHardwareLoadStatus hardwareStatus) {
  const auto startupStatus = config.startupStatus();
  const bool configRecordReady =
      startupStatus == voxone::config_format::ConfigRecordStatus::LOADED_V7 ||
      startupStatus == voxone::config_format::ConfigRecordStatus::MIGRATED_V5 ||
      startupStatus == voxone::config_format::ConfigRecordStatus::MIGRATED_V6;
  const bool hardwareReady =
      hardwareStatus == voxone::hardware::RuntimeHardwareLoadStatus::Loaded ||
      hardwareStatus ==
          voxone::hardware::RuntimeHardwareLoadStatus::DefaultMissing;
  return configRecordReady && hardwareReady &&
      config.storageMode() == voxone::config_format::ConfigStorageMode::V7;
}

bool currentBootControlPlaneReady(bool httpServerReady) {
  return voxone::ota::bootControlPlaneReady(
      httpServerReady,
      network.status == CONNECTED && network.ready(),
      network.status == SOFT_AP);
}

void completeBootHealth(
    voxone::hardware::RuntimeHardwareLoadStatus hardwareStatus,
    bool netserverReady) {
  const bool configurationReady = bootConfigurationReady(hardwareStatus);
  // currentWwwReady is deliberately not required: an older compatible
  // SPIFFS can serve its assets, while embedded /api/ready and /emergency
  // remain available independently of the current web bundle.
  const bool dataReady = config.spiffsMounted && config.webUpdateDataReady &&
      config.wifiConfigReady && config.radioPlaylistReady;
  const bool httpServerReady = netserverReady && netserver.started();
  const bool controlPlaneReady =
      currentBootControlPlaneReady(httpServerReady);
  const bool runtimeReady = httpServerReady && display.ready() && player.ready();
  if (!configurationReady)
    voxone::ota::reportBootFatal(voxone::ota::Failure::Configuration);
  else if (!dataReady)
    voxone::ota::reportBootFatal(voxone::ota::Failure::DataPartition);
  else if (!runtimeReady)
    voxone::ota::reportBootFatal(voxone::ota::Failure::RuntimeService);
  voxone::ota::reportBootSetup(
      configurationReady, dataReady, runtimeReady, controlPlaneReady);
  powerManager.setNormalReady(configurationReady && dataReady && runtimeReady);
}

void startSecurityRecoveryDisplay() {
  const auto hardwareStatus =
      voxone::hardware::loadRuntimeHardwareConfig();
  const auto selection = voxone::display_backend::select(
      voxone::hardware::runtimeHardwareConfig(),
      voxone::hardware::currentHardware(),
      voxone::display_backend::compiledBackends(
          voxone::hardware::currentHardware()));
  voxone::display_backend::beginActivation(
      voxone::hardware::runtimeHardwareConfig(), selection);
  const auto plan = voxone::display_backend::activationPlan(selection);
  display.configureRuntime(plan.runRenderer);
  Serial.printf("##[BOOT]# SECURITY Recovery display hardware=%s backend=%s\n",
                voxone::hardware::runtimeHardwareLoadStatusName(hardwareStatus),
                voxone::display_backend::controllerName(selection.controller));
  if (!plan.initializeBackend || !plan.runRenderer) return;
  if (!display.initSecurityRecovery())
    Serial.println("##[WARN]# SECURITY Recovery continues without display");
}
}  // namespace

#if USE_OTA
void setupOTA(){
  const auto runtime = config.runtimeSnapshot();
  if(strlen(runtime.mdnsName)>0)
    ArduinoOTA.setHostname(runtime.mdnsName);
#ifdef OTA_PASS
  ArduinoOTA.setPassword(OTA_PASS);
#endif
  ArduinoOTA
    .onStart([]() {
      player.sendCommand({PR_STOP, 0});
      transitionUiMode(UPDATING);
      serialCli.printf("Start OTA updating %s\n", ArduinoOTA.getCommand() == U_FLASH?"firmware":"filesystem");
    })
    .onEnd([]() {
      serialCli.printf("\nEnd OTA update, Rebooting...\n");
      ESP.restart();
    })
    .onProgress([](unsigned int progress, unsigned int total) {
      serialCli.printf("Progress OTA: %u%%\r", (progress / (total / 100)));
    })
    .onError([](ota_error_t error) {
      serialCli.printf("Error[%u]: ", error);
      if (error == OTA_AUTH_ERROR) {
        serialCli.printf("Auth Failed\n");
      } else if (error == OTA_BEGIN_ERROR) {
        serialCli.printf("Begin Failed\n");
      } else if (error == OTA_CONNECT_ERROR) {
        serialCli.printf("Connect Failed\n");
      } else if (error == OTA_RECEIVE_ERROR) {
        serialCli.printf("Receive Failed\n");
      } else if (error == OTA_END_ERROR) {
        serialCli.printf("End Failed\n");
      }
    });
  ArduinoOTA.begin();
}
#endif

void setup() {
  Serial.begin(115200);
#if !VOXONE_SERIALCLI_RX_ENABLED
  Serial.println("##[SERIALCLI]# RX commands disabled; UART0 TX-only build");
#endif
  voxone::ota::beginBootHealthMonitor();
  const bool factoryFirstBoot =
      voxone::factory_reset::consumeDeviceFactoryFirstBootBypass();
  const auto recoveryKeyState = factoryFirstBoot
      ? voxone::security_recovery::KeyState::Cancelled
      : voxone::security_recovery::detectBootKeyAtStartup();
  if (factoryFirstBoot) {
    voxone::security_recovery::suppressRuntimeKeyUntilRelease();
    Serial.println("##[BOOT]# Factory reset FIRST BOOT has priority over KEY");
  }
  const auto recoveryEvaluation =
      voxone::security_recovery::beginRecoverySession(recoveryKeyState);
  if (recoveryKeyState ==
      voxone::security_recovery::KeyState::Accepted) {
    Serial.printf("##[BOOT]# SECURITY recovery request state=%s result=%s "
                  "(diagnostic only)\n",
                  voxone::security_recovery::recoveryStateName(
                      recoveryEvaluation.state),
                  voxone::security_recovery::recoveryDiagnosticName(
                      recoveryEvaluation.diagnostic));
  }
  const auto restoreRecovery = voxone::config_restore::recoverAtBoot();
  if (restoreRecovery == voxone::config_restore::BootRecoveryStatus::Failed) {
    Serial.println("##[ERROR]# Config restore recovery failed; boot halted");
    voxone::ota::reportBootFatal(voxone::ota::Failure::ConfigRestore);
    for (;;) delay(1000);
  }
  if (restoreRecovery == voxone::config_restore::BootRecoveryStatus::Recovered)
    Serial.println("##[BOOT]# Incomplete config restore rolled back");
  const auto firstBootRecovery =
      voxone::first_boot_transaction::
          recoverDeviceFirstBootTransactionAtBoot();
  if (firstBootRecovery ==
      voxone::first_boot_transaction::RecoveryStatus::Failed) {
    Serial.println(
        "##[ERROR]# FIRST BOOT transaction recovery failed; boot halted");
    Serial.println(
        "##[RECOVERY]# USB restore required: restore a verified, "
        "device-specific NVS and SPIFFS backup; do not erase only the "
        "FIRST BOOT marker");
    for (;;) delay(1000);
  }
  if (firstBootRecovery ==
      voxone::first_boot_transaction::RecoveryStatus::Recovered)
    Serial.println("##[BOOT]# Incomplete FIRST BOOT transaction rolled back");
  const auto recoveryApResult =
      voxone::security_recovery::beginSecurityRecoveryAp(millis());
  if (voxone::security_recovery::securityRecoveryApOwnsRuntime()) {
    Serial.printf("##[BOOT]# SECURITY Recovery AP result=%s exclusive=1\n",
                  voxone::security_recovery::recoveryApStartResultName(
                      recoveryApResult));
    if (recoveryApResult ==
        voxone::security_recovery::RecoveryApStartResult::Active)
      startSecurityRecoveryDisplay();
    return;
  }
  const auto runtimeHardwareStatus =
      voxone::hardware::loadRuntimeHardwareConfig();
  Serial.printf("##[BOOT]#\truntime hardware: %s "
                "(display/input/audio selection active)\n",
                voxone::hardware::runtimeHardwareLoadStatusName(
                    runtimeHardwareStatus));
  const auto displaySelection = voxone::display_backend::select(
      voxone::hardware::runtimeHardwareConfig(),
      voxone::hardware::currentHardware(),
      voxone::display_backend::compiledBackends(
          voxone::hardware::currentHardware()));
  Serial.printf("##[BOOT]#\tRuntime HW display: %s\n",
                voxone::display_backend::runtimeDisplayName(
                    displaySelection.display));
  Serial.printf("##[BOOT]#\tDisplay backend: %s\n",
                voxone::display_backend::controllerName(
                    displaySelection.controller));
  Serial.printf("##[BOOT]#\tDisplay profile: %s\n",
                voxone::display_backend::profileName(displaySelection.profile));
  voxone::display_backend::beginActivation(
      voxone::hardware::runtimeHardwareConfig(), displaySelection);
  display.configureRuntime(
      voxone::display_backend::activationPlan(displaySelection).runRenderer);
  if (voxone::hardware::hardwareCapabilities().supportsDacHardwareMute)
    dacMute.begin();
#if defined(RGB_BUILTIN) && \
    defined(PIN_NEOPIXEL) && PIN_NEOPIXEL == 48
  neopixelWrite(RGB_BUILTIN, 0, 0, 0);
#endif
  if(REAL_LEDBUILTIN!=255) pinMode(REAL_LEDBUILTIN, OUTPUT);
  config.init();
  powerManager.begin();
  (void)voxone::display_scroll::initializeScrollSettingsRuntimePersistent();
  btRuntime.start();
#if VOXONE_INCLUDE_DSP
  const auto dspConfig = config.runtimeSnapshot();
  voxone::dsp::initDspRuntime(
      {dspConfig.bass, dspConfig.middle, dspConfig.treble});
#endif
  if (voxone::hardware::hardwareCapabilities().supportsSdCard) {
    voxone::sd_card::prepareSharedBus();
    voxone::sd_card::begin();
  }
  display.init();
  player.init();
  if (config.startupVolumeInvalid())
    player.setError("Nieprawidlowa glosnosc startowa");
  network.begin();
  #if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
    if (btRuntime.physicalStarted()) {
      btLink.begin();
      sourceManagerBegin();
    }
  #endif
  #if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE && VOXONE_BT_I2S_RX_ENABLED
    if (btRuntime.physicalStarted()) btAudioInput.begin();
  #endif
  logNvsStats();
  bool netserverReady = false;
  if (network.status != CONNECTED) {
    netserverReady = netserver.begin();
    config.clearSessionRadioSelection();
    sourceManagerResetForStartup();
    initControls();
    display.putRequest(DSP_START);
    while(!display.ready()) { serviceSystemRestart(); delay(10); }
    completeBootHealth(runtimeHardwareStatus, netserverReady);
    return;
  }
  config.initRadioPlaylist();
  netserverReady = netserver.begin();
  sourceManagerResetForStartup();
  initControls();
  display.putRequest(DSP_START);
  while(!display.ready()) { serviceSystemRestart(); delay(10); }
  #if USE_OTA
    setupOTA();
  #endif
  player.lockOutput=false;
  // Startup selection is session-only; the playlist is retained without PLAY.
  completeBootHealth(runtimeHardwareStatus, netserverReady);
}

void loop() {
  serviceSystemRestart();
  if (systemRestartPending()) { delay(1); return; }
  if (voxone::security_recovery::securityRecoveryApOwnsRuntime()) {
    voxone::security_recovery::serviceSecurityRecoveryAp(millis());
    display.serviceSecurityRecovery();
    delay(1);
    return;
  }
  const uint32_t loopStartedUs = micros();
  displayMode_e systemMode;
  if (uiSystemModeRequest(updateProgress(), systemMode))
    transitionUiMode(systemMode);
  timekeeper.loop1();
  serialCli.loop();
  network.loop();
  sourceManagerServiceRequests();
  voxone::dlna_menu::service();
  voxone::ota::serviceBootHealth(
      currentBootControlPlaneReady(netserver.started()));
  #if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
    if (btRuntime.physicalStarted()) {
      btLink.loop();
      // STATUS_BEGIN clears session fields before STATUS_END completes them.
      // Do not let consumers treat that partial snapshot as a disconnect.
      if (!btLink.firmwareUpdateInProgress() &&
          !btLink.hasIncompleteOnlineSnapshot()) sourceManagerLoop();
    }
    netserver.serviceBtFirmwareUpdate();
  #endif
  serviceSourceManagerUiEvents();
  netserver.serviceUpdateRestart();
  netserver.serviceScrollSettings();
  #if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE && VOXONE_BT_I2S_RX_ENABLED
    if (btRuntime.physicalStarted() &&
        !btLink.hasIncompleteOnlineSnapshot())
      btAudioInput.loop(btLink.state(),
                        powerManager.controlCommandsAllowed() &&
                            player.localAudioAvailable() &&
                            bluetoothSessionAuthorized() &&
                            !player.sourceMediaActive(),
                        player.getSampleRate(), millis(),
                        player.sourceMediaActive());
  #endif
  if (network.status == CONNECTED || network.status == DISCONNECTED ||
      player.sourceMediaBusy()) {
    player.loop();
#if USE_OTA
    ArduinoOTA.handle();
#endif
  }
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  if (voxone::hardware::hardwareCapabilities().supportsDacHardwareMute) {
    const BtLinkState& bt = btLink.state();
    const BtRuntimeStatus btStatus = btRuntime.status(bt.runtimeAvailable,
                                                      bt.connected);
#if VOXONE_BT_I2S_RX_ENABLED
    const bool btStreamStarted = btAudioInput.bluetoothOutputActive();
#else
    const bool btStreamStarted = false;
#endif
    const DacPlaybackState dacPlayback = dacPlaybackForSource(
        powerManager.controlCommandsAllowed() &&
            player.localAudioAvailable() && bluetoothSessionAuthorized() &&
            !player.sourceMediaActive(),
        player.isRunning(),
        !btLink.hasIncompleteOnlineSnapshot() && btStatus.btOnline &&
            btStatus.btConnected && btStreamStarted,
        bt.playback);
    dacMute.update(dacPlayback, systemUpdateAudioBlocked());
  }
#endif
  loopControls();
  powerManager.loop();
  // Async HTTP/WebSocket callbacks only mutate the runtime snapshot. Keep
  // EEPROM/NVS commits on Arduino's main loop task, outside the network task.
  config.servicePendingSave();
  // Keep JSON/WebSocket generation on Arduino's Core 0 loopTask, away from
  // the renderer stack.
  netserver.loop();
  const uint32_t loopElapsedUs = micros() - loopStartedUs;
  if (loopElapsedUs > enduranceMaximumLoopUs)
    enduranceMaximumLoopUs = loopElapsedUs;
  reportEnduranceHealth(millis());
  // On SMP builds Arduino's loopTask immediately calls loop() again without
  // yielding.  The first-boot AP path is otherwise fully non-blocking, so it
  // can starve IDLE0 (and the Wi-Fi task sharing Core 0) until the task
  // watchdog fires.  Give the scheduler one tick while the captive portal is
  // active; connected audio operation keeps its existing cadence.
  if (network.status == SOFT_AP) delay(1);
}

#include "core/audiohandlers.h"
