#ifndef VOXONE_SOURCE_MANAGER_H
#define VOXONE_SOURCE_MANAGER_H

#include "options.h"
#include "display.h"
#include "source_catalog.h"
#include <stdint.h>

// Radio intent exists on targets without Bluetooth as well.
void sourceManagerRadioCommandQueued(bool play, uint16_t station);
void sourceManagerRadioPlayConsumed();
void sourceManagerRadioStopConsumed();
void sourceManagerPlaylistSelectionCleared();
bool sourceManagerRadioResumeAllowed();
bool sourceManagerRadioPlayIntent();
void sourceManagerResetForStartup();
void sourceManagerDiscardPendingRequests();
void sourceManagerBeginMedia(SourceId source, const char* title,
                             const char* artist);
void sourceManagerPauseMedia();
void sourceManagerRestorePausedMedia(SourceId source);
void sourceManagerClearPausedMedia();
void sourceManagerEndMedia();
void sourceManagerReturnAfterUserMediaStop(SourceId previous);
enum class ActiveSource : uint8_t;
bool sourceManagerSelectSource(ActiveSource source);
bool sourceManagerSelectSource(SourceId source);
// Network callbacks only publish a request. The main loop performs the
// potentially stack-heavy BT snapshot and source transition.
bool sourceManagerRequestSource(SourceId source);
void sourceManagerServiceRequests();

enum class SourceManagerEventType : uint8_t {
  EVENT_NONE,
  EVENT_SOURCE_CHANGED,
};

struct SourceManagerEvent {
  SourceManagerEventType type = SourceManagerEventType::EVENT_NONE;
  SourceId source = SourceId::Web;
};

bool sourceManagerTakeEvent(SourceManagerEvent& event);
bool sourceManagerSourceAvailable(SourceId source);
uint8_t sourceManagerSourceMask();
SourceId sourceManagerActiveSource();
struct SourceWebSnapshot {
  DisplaySourceKind kind = DisplaySourceKind::Radio;
  bool connected = false;
  DisplayPlaybackState playback = DisplayPlaybackState::Stopped;
  uint32_t sampleRate = 0;
  char btName[97]{};
  char peerName[97]{};
  char artist[193]{};
  char title[193]{};
};

void sourceManagerWebSnapshot(SourceWebSnapshot& snapshot);

#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
#include "bt_transport.h"
#include "bt_link_protocol.h"
#include "source_vu_state.h"

void sourceManagerBegin();
void sourceManagerLoop();
void sourceManagerStopForUpdate();
bool bluetoothSourceSelected();
bool bluetoothAudioOutputAllowed();
bool bluetoothSessionAuthorized();
bool bluetoothPhysicallyConnected();
SourceVuView sourceManagerDisplayVu(uint16_t dimension = 100);
bool radioI2SOutputEnabled();
#if VOXONE_BT_I2S_RX_ENABLED
uint16_t sourceManagerGetVuLevel(uint16_t dimension, bool& playing);
#endif
bool bluetoothTransportAvailable();
bool sourceManagerStepBluetoothVolume(int8_t delta);
bool sourceManagerSetBluetoothVolume(uint8_t user);
void sourceManagerApplyConfiguredBluetoothVolume();
bool sourceManagerTransport(BtTransportInput input);
#endif

#endif
