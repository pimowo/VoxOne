#include "../src/core/bt_link_protocol.h"
#include "../src/core/source_manager_state.h"

#include <cassert>
#include <cstring>
#include <string>
#include <vector>

struct LinkHarness {
  std::vector<std::string> sent;
  std::vector<BtLinkEvent> events;
  BtLinkProtocol link;

  LinkHarness() : link(&LinkHarness::send, &LinkHarness::event, this) {}

  static void send(void* context, const char* command) {
    static_cast<LinkHarness*>(context)->sent.emplace_back(command);
  }
  static void event(void* context, BtLinkEvent value) {
    static_cast<LinkHarness*>(context)->events.push_back(value);
  }
  void line(const std::string& text, uint32_t nowMs) {
    for (char byte : text) link.feed(byte, nowMs);
    link.feed('\r', nowMs);
    link.feed('\n', nowMs);
  }
};

int main() {
  // FW 0.6.8-dev / PROTO 2 production STATUS grammar (VoxOneBT
  // UartProtocol::sendStatus). Shared parser is used by M0 and DIN0 too.
  LinkHarness currentFirmware;
  currentFirmware.link.begin(0);
  for (const char* line : {"READY", "STATUS_BEGIN", "PROTO 2",
       "FW_VERSION 0.6.8-dev", "BT_NAME VoxOneBT-fixture",
       "BT_DEFAULT_NAME VoxOneBT-fixture",
       "CAPS A2DP AVRCP ABSVOL I2S_TX DIAG VU_RAW FW_UPDATE VOL_SESSION_1 NAME_SET_1",
       "OTA_STATE NOT_PENDING", "CONNECTED", "DEVICE Test phone",
       "PLAYING", "SAMPLE_RATE 48000", "VOLUME 64", "STATUS_END"})
    currentFirmware.line(line, 10);
  assert(currentFirmware.link.state().runtimeAvailable);
  assert(currentFirmware.link.volumeSessionCapable());
  assert(currentFirmware.link.state().sampleRate == 48000);
  assert(currentFirmware.link.state().connected);
  assert(currentFirmware.link.nameChangeCapable());
  assert(!currentFirmware.link.setBroadcastName(""));
  assert(!currentFirmware.link.setBroadcastName("bad\nname"));
  assert(currentFirmware.link.setBroadcastName("VoxOneBT Nowe"));
  assert(currentFirmware.sent.back() == "SET_BT_NAME VoxOneBT Nowe");
  assert(currentFirmware.link.setBroadcastName("VoxOneBT Łódź"));
  assert(currentFirmware.sent.back() == "SET_BT_NAME VoxOneBT Łódź");
  assert(std::strcmp(currentFirmware.link.state().btName,
                     "VoxOneBT-fixture") == 0);
  assert(currentFirmware.link.resetBroadcastName());
  assert(currentFirmware.sent.back() == "RESET_BT_NAME");
  currentFirmware.line("READY", 15);
  assert(!currentFirmware.link.nameChangeCapable());
  assert(currentFirmware.link.state().btName[0] == '\0');
  for (const char* line : {"STATUS_BEGIN", "PROTO 2",
       "FW_VERSION 0.6.8-dev", "BT_NAME VoxOneBT Nowe",
       "BT_DEFAULT_NAME VoxOneBT-fixture",
       "CAPS A2DP NAME_SET_1", "OTA_STATE VALID",
       "DISCONNECTED", "STOPPED", "STATUS_END"})
    currentFirmware.line(line, 18);
  assert(currentFirmware.link.state().runtimeAvailable);
  assert(std::strcmp(currentFirmware.link.state().btName,
                     "VoxOneBT Nowe") == 0);
  assert(std::strcmp(currentFirmware.link.state().firmwareVersion, "0.6.8-dev") == 0);
  currentFirmware.line("DISCONNECTED", 20);
  assert(!currentFirmware.link.state().connected);

  LinkHarness link;
  link.link.begin(0);
  assert(link.sent.size() == 1 && link.sent[0] == "GET_STATUS");
  assert(!link.link.state().runtimeAvailable);

  // Startup announcement cannot cause a GET_STATUS loop.
  link.line("READY", 10);
  link.line("PROTO 2", 11);
  link.line("FW_VERSION 0.6.1-dev", 12);
  link.line("BT_NAME VoxOneBT-00000C", 13);
  link.line("CAPS AVRCP,A2DP,VOLUME,VOL_SESSION_1", 14);
  assert(link.sent.size() == 1);
  assert(!link.link.state().runtimeAvailable);

  // Snapshot boundaries and asynchronous events may be interleaved.
  link.line("STATUS_END", 15);
  assert(!link.link.state().runtimeAvailable);
  link.line("STATUS_BEGIN", 20);
  link.line("PROTO 2", 20);
  link.line("FW_VERSION 0.6.1-dev", 20);
  link.line("CAPS AVRCP,A2DP,VOLUME,VOL_SESSION_1", 20);
  link.line("OTA_STATE NOT_PENDING", 20);
  link.line("CONNECTED", 21);
  link.line("DEVICE Telefon Żółć", 22);
  link.line("PLAYING", 23);
  const std::string polish = "Zażółć gęślą jaźń — Łódź";
  link.line("ARTIST " + polish, 24);
  link.line("PONG", 25);
  link.line("TITLE Tytuł Śląsk", 26);
  link.line("ALBUM Płyta", 27);
  link.line("VOLUME 73", 28);
  link.line("VOL_SESSION_BEGIN 123 4", 28);
  link.line("VOL_SNAPSHOT 123 4 1 73", 28);
  link.line("SAMPLE_RATE 44100", 29);
  assert(!link.link.volumeSessionCapable());
  link.line("STATUS_END", 30);
  assert(link.link.state().runtimeAvailable);
  assert(!link.link.nameChangeCapable());
  assert(link.link.state().protocolVersion == 2);
  assert(std::strcmp(link.link.state().firmwareVersion, "0.6.1-dev") == 0);
  assert(std::strcmp(link.link.state().btName, "VoxOneBT-00000C") == 0);
  assert(std::strcmp(link.link.state().capabilities,
                     "AVRCP,A2DP,VOLUME,VOL_SESSION_1") == 0);
  assert(link.link.volumeSessionCapable());
  assert(link.link.state().connected);
  assert(link.link.state().playback == BtPlayback::Playing);
  assert(std::strcmp(link.link.state().peerName, "Telefon Żółć") == 0);
  assert(std::strcmp(link.link.state().artist, polish.c_str()) == 0);
  assert(link.link.state().volume == 73);
  assert(link.link.state().sampleRate == 44100);
  link.line("VU 12000 3000", 31);
  assert(link.link.state().rawVuLeft == 12000);
  assert(link.link.state().rawVuRight == 3000);
  assert(link.link.state().rawVuLastMs == 31);
  link.line("VU 32769 1", 32);
  link.line("VU 1 -1", 33);
  link.line("VU 1 2 3", 34);
  assert(link.link.state().rawVuLeft == 12000);
  assert(link.link.state().rawVuLastMs == 31);
  assert(link.events.size() == 1 && link.events[0] == BtLinkEvent::Online);
  assert(link.sent.size() == 2 && link.sent[1] == "GET_DIAG");

  // Session frames never authorize themselves. A complete status without the
  // exact capability token discards the bounded pre-END BEGIN/SNAPSHOT queue.
  LinkHarness noCapability;
  noCapability.link.begin(0);
  noCapability.line("STATUS_BEGIN", 1);
  noCapability.line("PROTO 2", 2);
  noCapability.line("FW_VERSION 0.6.7-dev", 3);
  noCapability.line("CAPS A2DP AVRCP ABSVOL VOL_SESSION_10", 4);
  noCapability.line("OTA_STATE NOT_PENDING", 5);
  noCapability.line("CONNECTED", 6);
  noCapability.line("VOL_SESSION_BEGIN 50 1", 7);
  noCapability.line("VOL_SNAPSHOT 50 1 1 60", 8);
  noCapability.line("VOL_PEER 50 1 2 70", 9);
  assert(!noCapability.link.volumeSessionCapable());
  noCapability.line("STATUS_END", 10);
  assert(noCapability.link.state().runtimeAvailable);
  assert(noCapability.link.state().connected);
  assert(!noCapability.link.volumeSessionCapable());
  BtVolumeSessionEvent rejectedEvent;
  assert(!noCapability.link.takeVolumeSessionEvent(rejectedEvent));

  // Capability is insufficient without A2DP, and session-like input from an
  // old peer remains unauthorized.
  LinkHarness disconnectedCapability;
  disconnectedCapability.link.begin(0);
  disconnectedCapability.line("STATUS_BEGIN", 1);
  disconnectedCapability.line("PROTO 2", 2);
  disconnectedCapability.line("FW_VERSION 0.6.7-dev", 3);
  disconnectedCapability.line("CAPS A2DP VOL_SESSION_1", 4);
  disconnectedCapability.line("OTA_STATE NOT_PENDING", 5);
  disconnectedCapability.line("DISCONNECTED", 6);
  disconnectedCapability.line("VOL_SESSION_BEGIN 51 1", 7);
  disconnectedCapability.line("VOL_SNAPSHOT 51 1 1 60", 8);
  disconnectedCapability.line("STATUS_END", 9);
  assert(disconnectedCapability.link.state().runtimeAvailable);
  assert(!disconnectedCapability.link.volumeSessionCapable());

  // PROTO other than 2 cannot authorize the extension even with an exact CAP.
  LinkHarness wrongProtocol;
  wrongProtocol.link.begin(0);
  wrongProtocol.line("STATUS_BEGIN", 1);
  wrongProtocol.line("PROTO 3", 2);
  wrongProtocol.line("FW_VERSION 0.6.7-dev", 3);
  wrongProtocol.line("CAPS A2DP VOL_SESSION_1", 4);
  wrongProtocol.line("OTA_STATE NOT_PENDING", 5);
  wrongProtocol.line("CONNECTED", 6);
  wrongProtocol.line("STATUS_END", 7);
  assert(!wrongProtocol.link.volumeSessionCapable());

  // Losing the advertised capability revokes trust. Delayed session frames
  // remain unauthorized and the next STATUS_BEGIN removes them before a
  // fresh in-snapshot BEGIN/SNAPSHOT restores the session deterministically.
  LinkHarness trustRecovery;
  trustRecovery.link.begin(0);
  trustRecovery.line("STATUS_BEGIN", 1);
  trustRecovery.line("PROTO 2", 2);
  trustRecovery.line("FW_VERSION 0.6.7-dev", 3);
  trustRecovery.line("CAPS A2DP VOL_SESSION_1", 4);
  trustRecovery.line("OTA_STATE NOT_PENDING", 5);
  trustRecovery.line("CONNECTED", 6);
  trustRecovery.line("VOL_SESSION_BEGIN 60 1", 7);
  trustRecovery.line("VOL_SNAPSHOT 60 1 1 45", 8);
  trustRecovery.line("STATUS_END", 9);
  assert(trustRecovery.link.volumeSessionCapable());
  assert(trustRecovery.link.takeVolumeSessionEvent(rejectedEvent));
  assert(trustRecovery.link.takeVolumeSessionEvent(rejectedEvent));
  assert(!trustRecovery.link.takeVolumeSessionEvent(rejectedEvent));

  trustRecovery.line("STATUS_BEGIN", 10);
  assert(!trustRecovery.link.volumeSessionCapable());
  trustRecovery.line("PROTO 2", 11);
  trustRecovery.line("FW_VERSION 0.6.7-dev", 12);
  trustRecovery.line("CAPS A2DP AVRCP", 13);
  trustRecovery.line("OTA_STATE NOT_PENDING", 14);
  trustRecovery.line("CONNECTED", 15);
  trustRecovery.line("VOL_SESSION_BEGIN 60 1", 16);
  trustRecovery.line("VOL_PEER 60 1 2 80", 17);
  trustRecovery.line("STATUS_END", 18);
  assert(!trustRecovery.link.volumeSessionCapable());
  assert(!trustRecovery.link.takeVolumeSessionEvent(rejectedEvent));
  trustRecovery.line("VOL_SESSION_BEGIN 60 1", 19);
  trustRecovery.line("VOL_PEER 60 1 3 81", 20);
  assert(!trustRecovery.link.volumeSessionCapable());

  trustRecovery.line("STATUS_BEGIN", 21);
  trustRecovery.line("PROTO 2", 22);
  trustRecovery.line("FW_VERSION 0.6.7-dev", 23);
  trustRecovery.line("CAPS A2DP VOL_SESSION_1", 24);
  trustRecovery.line("OTA_STATE NOT_PENDING", 25);
  trustRecovery.line("CONNECTED", 26);
  trustRecovery.line("VOL_SESSION_BEGIN 60 1", 27);
  trustRecovery.line("VOL_SNAPSHOT 60 1 3 81", 28);
  assert(!trustRecovery.link.volumeSessionCapable());
  trustRecovery.line("STATUS_END", 29);
  assert(trustRecovery.link.volumeSessionCapable());
  assert(trustRecovery.link.takeVolumeSessionEvent(rejectedEvent));
  assert(rejectedEvent.kind == BtVolumeSessionEventKind::Begin &&
         rejectedEvent.fromStatus);
  assert(trustRecovery.link.takeVolumeSessionEvent(rejectedEvent));
  assert(rejectedEvent.kind == BtVolumeSessionEventKind::Snapshot &&
         rejectedEvent.fromStatus);
  assert(!trustRecovery.link.takeVolumeSessionEvent(rejectedEvent));
  assert(link.link.play());
  assert(link.link.pause());
  assert(link.link.next());
  assert(link.link.prev());
  assert(link.sent.size() == 6);
  assert(link.sent[2] == "PLAY" && link.sent[3] == "PAUSE");
  assert(link.sent[4] == "NEXT" && link.sent[5] == "PREV");
  assert(!link.link.setVolume(128));
  assert(link.link.setVolume(0));
  assert(link.sent.back() == "SET_VOLUME 0");
  assert(link.link.setVolume(127));
  assert(link.sent.back() == "SET_VOLUME 127");
  BtVolumeSessionCommand sessionCommand;
  sessionCommand.session = {123, 4};
  sessionCommand.commandSequence = 8;
  sessionCommand.absoluteVolume = 74;
  assert(link.link.setSessionVolume(sessionCommand));
  assert(link.sent.back() == "SET_VOLUME_SESSION 123 4 8 74");
  BtVolumeSessionEvent sessionEvent;
  assert(link.link.takeVolumeSessionEvent(sessionEvent));
  assert(sessionEvent.kind == BtVolumeSessionEventKind::Begin &&
         sessionEvent.fromStatus);
  assert(link.link.takeVolumeSessionEvent(sessionEvent));
  assert(sessionEvent.kind == BtVolumeSessionEventKind::Snapshot);
  assert(sessionEvent.sequence == 1 && sessionEvent.absoluteVolume == 73 &&
         sessionEvent.fromStatus);
  link.line("VOL_PEER 123 4 2 75", 38);
  link.line("VOL_LOCAL_ACK 123 4 3 8 74", 38);
  link.line("VOL_UNKNOWN 122 9 4 76", 38);
  link.line("VOL_SESSION_END 123 4", 38);
  assert(link.link.takeVolumeSessionEvent(sessionEvent));
  assert(sessionEvent.kind == BtVolumeSessionEventKind::PeerVolume);
  assert(link.link.takeVolumeSessionEvent(sessionEvent));
  assert(sessionEvent.kind == BtVolumeSessionEventKind::LocalAck &&
         sessionEvent.commandSequence == 8);
  assert(link.link.takeVolumeSessionEvent(sessionEvent));
  assert(sessionEvent.kind == BtVolumeSessionEventKind::Unknown);
  assert(link.link.takeVolumeSessionEvent(sessionEvent));
  assert(sessionEvent.kind == BtVolumeSessionEventKind::End);
  assert(!link.link.takeVolumeSessionEvent(sessionEvent));
  assert(link.link.state().volume == 73);  // Only a phone callback changes state.
  const size_t sentBeforeVolumeCallback = link.sent.size();
  const uint32_t revisionBeforeVolumeCallback = link.link.state().volumeRevision;
  link.line("VOLUME 73", 39);
  assert(link.link.state().volumeRevision == revisionBeforeVolumeCallback + 1);
  assert(link.sent.size() == sentBeforeVolumeCallback);

  link.line("PAUSED", 40);
  assert(link.link.state().playback == BtPlayback::Paused);
  assert(link.link.state().artist[0] == '\0');
  assert(link.link.state().title[0] == '\0');
  assert(link.link.state().sampleRate == 44100);
  assert(!link.link.state().sampleRateFresh);
  assert(link.link.state().rawVuLeft == 0);
  assert(link.link.state().rawVuLastMs == 0);
  link.line("VU 8000 4000", 41);
  assert(link.link.state().rawVuLeft == 0);
  assert(link.link.state().rawVuRight == 0);
  assert(link.link.state().rawVuLastMs == 0);
  const std::string longMetadata(192, 'A');
  link.line("ARTIST " + longMetadata, 42);
  assert(link.link.state().artist[0] == '\0');
  link.line("ARTIST " + std::string(193, 'B'), 43);
  assert(link.link.state().artist[0] == '\0');
  link.line("TITLE " + std::string(260, 'C'), 44);
  assert(link.link.state().title[0] == '\0');
  link.line("VOLUME -1", 45);
  link.line("SAMPLE_RATE nope", 46);
  link.line("NOT_A_MESSAGE", 47);
  assert(link.link.state().volume == 73);
  assert(link.link.state().sampleRate == 44100);
  assert(!link.link.state().sampleRateFresh);
  link.line("TITLE Po przepełnieniu", 48);
  assert(link.link.state().title[0] == '\0');
  link.line("PLAYING", 49);
  assert(link.link.state().artist[0] == '\0');
  link.line("ARTIST " + longMetadata, 49);
  assert(std::strcmp(link.link.state().artist, longMetadata.c_str()) == 0);

  link.line("DIAG_BEGIN", 50);
  link.line("RESET_REASON POWERON", 51);
  link.line("UPTIME 12345", 52);
  link.line("HEAP 67890", 53);
  link.line("MIN_HEAP 54321", 54);
  link.line("DIAG_END", 55);
  assert(link.events.back() == BtLinkEvent::Diagnostics);
  assert(std::strcmp(link.link.diagnostics().resetReason, "POWERON") == 0);
  assert(link.link.diagnostics().uptime == 12345);
  assert(link.link.diagnostics().heap == 67890);
  assert(link.link.diagnostics().minHeap == 54321);

  link.link.tick(5055);
  assert(link.sent.back() == "PING");
  link.line("PONG", 5100);
  link.link.tick(20099);
  assert(link.link.state().runtimeAvailable);
  link.link.tick(20100);
  assert(!link.link.state().runtimeAvailable);
  assert(link.events.back() == BtLinkEvent::Offline);
  assert(link.sent.back() == "GET_STATUS");
  const size_t eventCount = link.events.size();
  link.link.tick(20101);
  assert(link.events.size() == eventCount);

  link.line("READY", 20102);
  link.line("PROTO 2", 20103);
  link.line("FW_VERSION 0.6.1-dev", 20104);
  link.line("STATUS_BEGIN", 20105);
  link.line("DISCONNECTED", 20106);
  link.line("STOPPED", 20107);
  link.line("STATUS_END", 20108);
  assert(link.link.state().runtimeAvailable);
  assert(!link.link.state().connected);
  assert(link.link.state().peerName[0] == '\0');
  assert(link.link.state().artist[0] == '\0');
  assert(link.link.state().volume == -1);
  assert(link.link.state().rawVuLeft == 0);
  const size_t sentBeforeDisconnected = link.sent.size();
  assert(!link.link.play() && !link.link.pause());
  assert(!link.link.setVolume(50));
  assert(!link.link.next() && !link.link.prev());
  assert(link.sent.size() == sentBeforeDisconnected);
  assert(link.link.state().sampleRate == 0);
  assert(link.events.back() == BtLinkEvent::Online);

  link.line("CONNECTED", 20110);
  link.line("DEVICE Inny telefon", 20111);
  link.line("ARTIST Nowy utwór", 20112);
  link.line("VOLUME 27", 20113);
  link.line("DISCONNECTED", 20114);
  assert(!link.link.state().connected);
  assert(link.link.state().peerName[0] == '\0');
  assert(link.link.state().artist[0] == '\0');
  assert(link.link.state().playback == BtPlayback::Stopped);
  assert(link.link.state().volume == -1);

  // A later snapshot can span several main-loop iterations. Its cleared
  // session fields must not be consumed until STATUS_END arrives.
  LinkHarness fragmented;
  fragmented.link.begin(0);
  fragmented.line("PROTO 2", 1);
  fragmented.line("STATUS_BEGIN", 2);
  fragmented.line("CONNECTED", 3);
  fragmented.line("PLAYING", 3);
  fragmented.line("SAMPLE_RATE 44100", 4);
  fragmented.line("STATUS_END", 5);
  assert(fragmented.link.state().runtimeAvailable);
  assert(fragmented.link.state().connected);
  assert(!fragmented.link.hasIncompleteOnlineSnapshot());
  SourceManagerState snapshotSource;
  assert(snapshotSource.observe(fragmented.link.state()).btConnected);
  assert(snapshotSource.select(ActiveSource::Bluetooth,
                               fragmented.link.state()).activeChanged);
  fragmented.line("STATUS_BEGIN", 6);
  assert(fragmented.link.hasIncompleteOnlineSnapshot());
  assert(!fragmented.link.play());
  assert(!fragmented.link.setVolume(50));
  assert(!fragmented.link.state().connected);
  assert(fragmented.link.state().sampleRate == 0);
  // main.cpp skips Source Manager while the snapshot is incomplete.
  assert(snapshotSource.active() == ActiveSource::Bluetooth);
  fragmented.line("CONNECTED", 7);
  fragmented.line("PLAYING", 7);
  fragmented.line("SAMPLE_RATE 44100", 8);
  assert(fragmented.link.hasIncompleteOnlineSnapshot());
  fragmented.line("STATUS_END", 9);
  assert(!fragmented.link.hasIncompleteOnlineSnapshot());
  assert(fragmented.link.state().connected);
  assert(fragmented.link.state().sampleRate == 44100);
  assert(!snapshotSource.observe(fragmented.link.state()).activeChanged);
  fragmented.line("STATUS_BEGIN", 10);
  fragmented.line("STATUS_END", 11);
  assert(snapshotSource.observe(fragmented.link.state()).btDisconnected);
  assert(snapshotSource.active() == ActiveSource::Bluetooth);
  fragmented.line("STATUS_BEGIN", 12);
  fragmented.line("CONNECTED", 13);
  fragmented.line("STATUS_END", 14);
  assert(snapshotSource.observe(fragmented.link.state()).btConnected);
  assert(snapshotSource.active() == ActiveSource::Bluetooth);
  fragmented.link.suspend();
  assert(!fragmented.link.state().runtimeAvailable);
  assert(!fragmented.link.state().connected);
  assert(fragmented.events.back() == BtLinkEvent::Offline);
  assert(!fragmented.link.play());
  fragmented.link.begin(10);
  assert(!fragmented.link.state().runtimeAvailable);
  assert(fragmented.sent.back() == "GET_STATUS");

  // During OTA recovery, startup identity and incomplete STATUS snapshots
  // must not generate Online (and thus cannot confirm the sender).
  LinkHarness otaIdentity;
  otaIdentity.link.begin(0);
  otaIdentity.link.setUpdateExclusive(true);
  otaIdentity.line("READY", 1);
  otaIdentity.line("PROTO 2", 2);
  otaIdentity.line("FW_VERSION 0.6.1-dev", 3);
  otaIdentity.line("CAPS FW_UPDATE", 4);
  otaIdentity.line("STATUS_BEGIN", 5);
  otaIdentity.line("STATUS_END", 6);
  assert(!otaIdentity.link.state().runtimeAvailable);
  otaIdentity.line("STATUS_BEGIN", 7);
  otaIdentity.line("PROTO 2", 8);
  otaIdentity.line("FW_VERSION 0.6.2-dev", 9);
  otaIdentity.line("STATUS_END", 10);  // CAPS missing from this snapshot.
  assert(!otaIdentity.link.state().runtimeAvailable);
  otaIdentity.line("STATUS_BEGIN", 11);
  otaIdentity.line("FW_VERSION 0.6.2-dev", 12);
  otaIdentity.line("CAPS FW_UPDATE", 13);
  otaIdentity.line("STATUS_END", 14);  // PROTO missing.
  assert(!otaIdentity.link.state().runtimeAvailable);
  otaIdentity.line("STATUS_BEGIN", 15);
  otaIdentity.line("PROTO 2", 16);
  otaIdentity.line("CAPS FW_UPDATE", 17);
  otaIdentity.line("STATUS_END", 18);  // FW_VERSION missing.
  assert(!otaIdentity.link.state().runtimeAvailable);
  otaIdentity.line("STATUS_BEGIN", 19);
  otaIdentity.line("PROTO 2", 20);
  otaIdentity.line("FW_VERSION 0.6.2-dev", 21);
  otaIdentity.line("CAPS FW_UPDATE", 22);
  otaIdentity.line("OTA_STATE VALID", 23);
  otaIdentity.line("STATUS_END", 24);
  assert(otaIdentity.link.state().runtimeAvailable);
  assert(otaIdentity.link.state().otaState == BtOtaState::Valid);
  assert(std::strcmp(otaIdentity.link.state().firmwareVersion, "0.6.2-dev") == 0);
  assert(otaIdentity.events.size() == 2 && otaIdentity.events[0] == BtLinkEvent::Online &&
         otaIdentity.events[1] == BtLinkEvent::UpdateIdentity);

  const struct { const char* line; BtOtaState expected; } otaStates[] = {
    {"OTA_STATE NOT_PENDING", BtOtaState::NotPending},
    {"OTA_STATE PENDING_VERIFY", BtOtaState::PendingVerify},
    {"OTA_STATE VALID", BtOtaState::Valid},
    {"OTA_STATE CONFIRM_FAILED", BtOtaState::ConfirmFailed},
    {"OTA_STATE UNKNOWN", BtOtaState::Unknown}
  };
  for (const auto& sample : otaStates) {
    LinkHarness parsed;
    parsed.link.begin(0);
    parsed.link.setUpdateExclusive(true);
    parsed.line("READY", 1);
    parsed.line("STATUS_BEGIN", 2);
    parsed.line("PROTO 2", 3);
    parsed.line("FW_VERSION 0.6.2-dev", 4);
    parsed.line("CAPS FW_UPDATE", 5);
    parsed.line(sample.line, 6);
    parsed.line("STATUS_END", 7);
    assert(parsed.link.state().otaState == sample.expected);
    assert(parsed.events.size() == 2 && parsed.events.back() == BtLinkEvent::UpdateIdentity);
  }
  const struct { const char* first; const char* second; } rejectedOta[] = {
    {nullptr, nullptr},
    {"OTA_STATE FUTURE", nullptr},
    {"OTA_STATE", nullptr},
    {"OTA_STATE VALID", "OTA_STATE VALID"},
    {"OTA_STATE PENDING_VERIFY", "OTA_STATE VALID"}
  };
  for (const auto& sample : rejectedOta) {
    LinkHarness parsed;
    parsed.link.begin(0);
    parsed.link.setUpdateExclusive(true);
    parsed.line("READY", 1);
    parsed.line("OTA_STATE VALID", 2);  // Outside STATUS cannot count.
    parsed.line("STATUS_BEGIN", 3);
    parsed.line("PROTO 2", 4);
    parsed.line("FW_VERSION 0.6.2-dev", 5);
    parsed.line("CAPS FW_UPDATE", 6);
    if (sample.first) parsed.line(sample.first, 7);
    if (sample.second) parsed.line(sample.second, 8);
    parsed.line("STATUS_END", 9);
    assert(!parsed.link.state().runtimeAvailable && parsed.events.empty());
    parsed.line("STATUS_BEGIN", 10);
    parsed.line("PROTO 2", 11);
    parsed.line("FW_VERSION 0.6.2-dev", 12);
    parsed.line("CAPS FW_UPDATE", 13);
    parsed.line("OTA_STATE VALID", 14);
    parsed.line("STATUS_END", 15);
    assert(parsed.link.state().runtimeAvailable &&
           parsed.events.back() == BtLinkEvent::UpdateIdentity);
  }
  LinkHarness partialAfterOnline;
  partialAfterOnline.link.begin(0);
  partialAfterOnline.link.setUpdateExclusive(true);
  partialAfterOnline.line("READY", 1);
  partialAfterOnline.line("STATUS_BEGIN", 2);
  partialAfterOnline.line("PROTO 2", 3);
  partialAfterOnline.line("FW_VERSION 0.6.2-dev", 4);
  partialAfterOnline.line("CAPS FW_UPDATE", 5);
  partialAfterOnline.line("OTA_STATE PENDING_VERIFY", 6);
  partialAfterOnline.line("CONNECTED", 7);
  partialAfterOnline.line("STATUS_END", 8);
  assert(partialAfterOnline.link.state().runtimeAvailable &&
         partialAfterOnline.link.state().connected);
  const size_t completeEvents = partialAfterOnline.events.size();
  partialAfterOnline.line("STATUS_BEGIN", 9);
  partialAfterOnline.line("DISCONNECTED", 10);
  partialAfterOnline.line("STATUS_END", 11);
  assert(partialAfterOnline.events.size() == completeEvents);
  assert(partialAfterOnline.link.state().runtimeAvailable &&
         partialAfterOnline.link.state().connected);
  assert(partialAfterOnline.link.state().otaState == BtOtaState::PendingVerify);

  // The currently checked-out VoxOneBT source is protocol v1. Its repeated
  // READY must neither mark v2 available nor flood GET_STATUS requests.
  LinkHarness v1;
  v1.link.begin(0);
  v1.line("PROTO 1", 10);
  v1.line("READY", 11);
  assert(v1.sent.size() == 1);
  assert(v1.events.size() == 1 &&
         v1.events[0] == BtLinkEvent::UnsupportedProtocol);
  v1.link.tick(2000);
  assert(v1.sent.size() == 2);
  v1.line("PROTO 1", 2001);
  v1.line("READY", 2002);
  assert(v1.sent.size() == 2);
  assert(v1.events.size() == 1);
  v1.link.tick(4000);
  assert(v1.sent.size() == 3);
  assert(!v1.link.state().runtimeAvailable);

  // An explicit PLAY during STATUS_BEGIN/END must not disappear when the
  // partial snapshot temporarily clears connected. Dispatch once only after
  // the fresh snapshot proves that the same peer is still connected.
  LinkHarness deferred;
  deferred.link.begin(0);
  const auto snapshot = [](LinkHarness& h, uint32_t at, bool connected) {
    h.line("STATUS_BEGIN", at++);
    h.line("PROTO 2", at++);
    h.line("FW_VERSION 0.6.7-dev", at++);
    h.line("BT_NAME VoxOneBT-00000C", at++);
    h.line("CAPS A2DP AVRCP", at++);
    h.line("OTA_STATE NOT_PENDING", at++);
    h.line(connected ? "CONNECTED" : "DISCONNECTED", at++);
    h.line("STOPPED", at++);
    h.line("STATUS_END", at++);
  };
  snapshot(deferred, 1, true);
  assert(deferred.link.state().runtimeAvailable && deferred.link.state().connected);
  const size_t beforePlay = deferred.sent.size();
  deferred.line("STATUS_BEGIN", 20);
  assert(deferred.link.play());
  assert(deferred.link.pause());
  assert(deferred.link.play());
  assert(deferred.link.pause());
  assert(!deferred.link.play());  // Bounded FIFO rejects overflow.
  assert(deferred.sent.size() == beforePlay);
  deferred.line("PROTO 2", 21);
  deferred.line("FW_VERSION 0.6.7-dev", 22);
  deferred.line("BT_NAME VoxOneBT-00000C", 23);
  deferred.line("CAPS A2DP AVRCP", 24);
  deferred.line("OTA_STATE NOT_PENDING", 25);
  deferred.line("CONNECTED", 26);
  deferred.line("STOPPED", 27);
  deferred.line("STATUS_END", 28);
  assert(deferred.sent.size() == beforePlay + 4);
  assert(deferred.sent[beforePlay] == "PLAY");
  assert(deferred.sent[beforePlay + 1] == "PAUSE");
  assert(deferred.sent[beforePlay + 2] == "PLAY");
  assert(deferred.sent[beforePlay + 3] == "PAUSE");

  // If that complete snapshot reveals a disconnect, never replay PAUSE into
  // a later session, nor after a READY/offline transition.
  const size_t beforeDisconnect = deferred.sent.size();
  deferred.line("STATUS_BEGIN", 30);
  assert(deferred.link.pause());
  deferred.line("PROTO 2", 31);
  deferred.line("FW_VERSION 0.6.7-dev", 32);
  deferred.line("BT_NAME VoxOneBT-00000C", 33);
  deferred.line("CAPS A2DP AVRCP", 34);
  deferred.line("OTA_STATE NOT_PENDING", 35);
  deferred.line("DISCONNECTED", 36);
  deferred.line("STATUS_END", 37);
  assert(deferred.sent.size() == beforeDisconnect);
  snapshot(deferred, 40, true);
  assert(deferred.sent.size() == beforeDisconnect);
  deferred.line("STATUS_BEGIN", 50);
  assert(deferred.link.play());
  deferred.link.suspend();
  assert(deferred.sent.size() == beforeDisconnect);

  snapshot(deferred, 60, true);
  const size_t beforeReconnect = deferred.sent.size();
  deferred.line("STATUS_BEGIN", 70);
  assert(deferred.link.play());
  deferred.line("PROTO 2", 71);
  deferred.line("FW_VERSION 0.6.7-dev", 72);
  deferred.line("BT_NAME VoxOneBT-00000C", 73);
  deferred.line("CAPS A2DP AVRCP", 74);
  deferred.line("OTA_STATE NOT_PENDING", 75);
  deferred.line("DISCONNECTED", 76);
  deferred.line("CONNECTED", 77);
  deferred.line("STATUS_END", 78);
  assert(deferred.sent.size() == beforeReconnect);

  // Production STOP is admitted only after the module advertises it.
  LinkHarness stopCapable;
  stopCapable.link.begin(0);
  stopCapable.line("STATUS_BEGIN", 1);
  stopCapable.line("PROTO 2", 2);
  stopCapable.line("FW_VERSION 0.6.2-dev", 3);
  stopCapable.line("CAPS A2DP AVRCP AVRCP_STOP_1 BT_CTRL_1", 4);
  stopCapable.line("BT_SESSION 17 4", 4);
  stopCapable.line("OTA_STATE NOT_PENDING", 5);
  stopCapable.line("CONNECTED", 6);
  stopCapable.line("PLAYING", 7);
  stopCapable.line("ARTIST Fresh", 8);
  stopCapable.line("STATUS_END", 9);
  assert(stopCapable.link.stop());
  assert(stopCapable.sent.back() == "STOP_REQ 17 4 1");
  assert(stopCapable.link.state().controlPending);
  assert(stopCapable.link.state().playback == BtPlayback::Playing);
  stopCapable.line("BT_RESULT 17 4 1 ACCEPTED", 10);
  assert(stopCapable.link.state().controlPending);
  stopCapable.line("BT_RESULT 17 4 1 STACK_SUBMITTED", 10);
  assert(stopCapable.link.state().controlPending);
  stopCapable.line("STOPPED", 10);
  stopCapable.line("BT_RESULT 17 4 1 STOP_EFFECT", 10);
  assert(!stopCapable.link.state().controlPending);
  assert(std::strcmp(stopCapable.link.state().controlResult,
                     "STOP_EFFECT") == 0);
  assert(stopCapable.link.state().playback == BtPlayback::Stopped);
  assert(stopCapable.link.state().artist[0] == '\0');
  stopCapable.line("ARTIST Stale", 11);
  assert(stopCapable.link.state().artist[0] == '\0');

  stopCapable.line("PLAYING", 12);
  assert(stopCapable.link.stop());
  assert(stopCapable.sent.back() == "STOP_REQ 17 4 2");
  stopCapable.line("BT_RESULT 17 4 2 PAUSE_FALLBACK", 13);
  assert(stopCapable.link.state().controlPending);
  stopCapable.line("BT_RESULT 17 4 1 STOP_EFFECT", 14);
  assert(stopCapable.link.state().controlPending);
  stopCapable.line("BT_SESSION 17 5", 15);
  assert(!stopCapable.link.state().controlPending);
  assert(std::strcmp(stopCapable.link.state().controlResult,
                     "STALE_SESSION") == 0);
  stopCapable.line("BT_RESULT 17 4 2 PAUSE_EFFECT", 16);
  assert(std::strcmp(stopCapable.link.state().controlResult,
                     "STALE_SESSION") == 0);
  assert(stopCapable.link.standby());
  assert(stopCapable.sent.back() == "STANDBY_REQ 17 5 3");
  stopCapable.link.tick(6000);
  assert(!stopCapable.link.state().controlPending);
  assert(std::strcmp(stopCapable.link.state().controlResult,
                     "TIMEOUT") == 0);
  stopCapable.line("BT_RESULT 17 5 3 DISCONNECTED", 6001);
  assert(std::strcmp(stopCapable.link.state().controlResult,
                     "TIMEOUT") == 0);
  assert(stopCapable.link.wake());
  assert(stopCapable.sent.back() == "WAKE_REQ 17 5 4");
  stopCapable.line("BT_RESULT 17 5 4 READY", 6002);
  assert(!stopCapable.link.state().controlPending);
  assert(stopCapable.link.clearBonds());
  assert(stopCapable.sent.back() == "CLEAR_BONDS_REQ 17 5 5");
  stopCapable.line("BT_RESULT 17 5 5 BONDS_CLEARED", 6003);
  assert(std::strcmp(stopCapable.link.state().controlResult,
                     "BONDS_CLEARED") == 0);
  stopCapable.line("PLAYING", 6004);
  assert(stopCapable.link.stop());
  assert(stopCapable.link.cancelControl());
  assert(stopCapable.sent.back() == "CANCEL_REQ 17 5 7");
  stopCapable.line("BT_RESULT 17 5 6 STOP_EFFECT", 6005);
  assert(stopCapable.link.state().controlPending);
  stopCapable.line("BT_RESULT 17 5 7 CANCELLED", 6006);
  assert(!stopCapable.link.state().controlPending);

  LinkHarness freshRate;
  freshRate.link.begin(0);
  freshRate.line("STATUS_BEGIN", 1);
  freshRate.line("PROTO 2", 2);
  freshRate.line("FW_VERSION 0.6.7-dev", 3);
  freshRate.line("CAPS A2DP AVRCP", 4);
  freshRate.line("OTA_STATE NOT_PENDING", 5);
  freshRate.line("CONNECTED", 6);
  freshRate.line("PLAYING", 7);
  freshRate.line("SAMPLE_RATE 48000", 8);
  freshRate.line("STATUS_END", 9);
  assert(freshRate.link.state().sampleRateFresh);
  freshRate.line("PAUSED", 10);
  assert(!freshRate.link.state().sampleRateFresh);
  freshRate.line("STATUS_BEGIN", 11);
  freshRate.line("PROTO 2", 12);
  freshRate.line("FW_VERSION 0.6.7-dev", 13);
  freshRate.line("CAPS A2DP AVRCP", 14);
  freshRate.line("OTA_STATE NOT_PENDING", 15);
  freshRate.line("CONNECTED", 16);
  freshRate.line("PLAYING", 17);
  freshRate.line("SAMPLE_RATE 48000", 18);
  freshRate.line("STATUS_END", 19);
  assert(freshRate.link.state().sampleRate == 48000);
  assert(!freshRate.link.state().sampleRateFresh);
  freshRate.line("SAMPLE_RATE 48000", 20);
  assert(freshRate.link.state().sampleRateFresh);
}
