#ifndef display_h
#define display_h
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include "core_utils.h"
#include "ui_state.h"
#include "update_display_view.h"
#include "player_scroll_runtime.h"
#include "display_scroll.h"
#include "source_catalog.h"
#include "shutdown_sequence.h"
#include "../displays/display_profile.h"
#if VOXONE_DISPLAY_COMPILES_ST7796
#include "st7796_player_scroll.h"
#endif

enum class DisplaySourceKind : uint8_t {
    Radio, Bluetooth, HomeAssistant, Dlna, Local
};
inline const char* displaySourceLabel(DisplaySourceKind kind) {
    switch (kind) {
        case DisplaySourceKind::Radio: return "WEB";
        case DisplaySourceKind::Bluetooth: return "BT";
        case DisplaySourceKind::HomeAssistant: return "HA";
        case DisplaySourceKind::Dlna: return "DLNA";
        case DisplaySourceKind::Local: return "SD";
    }
    return "";
}
inline bool displayVolumeMuted(uint8_t /*userVolume*/, bool muted = false) {
    return muted;
}
inline const char* displayLoudLabel(bool active) {
    return active ? "LOUD" : "";
}
enum class DisplayDlnaMode : uint8_t { Unavailable, All, Random, One };
inline const char* displayDlnaModeLabel(DisplayDlnaMode mode) {
    switch (mode) {
        case DisplayDlnaMode::All: return "ALL";
        case DisplayDlnaMode::Random: return "RND";
        case DisplayDlnaMode::One: return "ONE";
        case DisplayDlnaMode::Unavailable: return "";
    }
    return "";
}
inline bool displaySlotVisible(const char* label) {
    return label && label[0] != '\0';
}
inline bool displayBluetoothTransportViewAvailable(
    bool runtimeEnabled, voxone::display_profile::ProfileId profile) {
    return runtimeEnabled &&
           (profile == voxone::display_profile::ProfileId::Oled128x32 ||
            profile == voxone::display_profile::ProfileId::Oled128x64 ||
            profile == voxone::display_profile::ProfileId::St7796_480x320 ||
            profile == voxone::display_profile::ProfileId::Oled256x64);
}
enum class DisplayPlaybackState : uint8_t { None, Stopped, Playing, Paused, Error };
inline bool displayVolumeFrameRed(uint8_t userVolume, bool muted,
                                 bool logicalDacMuted) {
    return displayVolumeMuted(userVolume, muted) || logicalDacMuted;
}
inline const char* displayPlaybackLabel(DisplayPlaybackState state) {
    switch (state) {
        case DisplayPlaybackState::None: return "";
        case DisplayPlaybackState::Playing: return "PLAY";
        case DisplayPlaybackState::Paused: return "PAUZA";
        case DisplayPlaybackState::Stopped: return "STOP";
        case DisplayPlaybackState::Error: return "Błąd";
    }
    return "STOP";
}
struct DisplaySourceView {
    DisplaySourceKind kind;
    bool connected;
    DisplayPlaybackState playback;
    const char* peerName;
    const char* artist;
    const char* title;
    uint32_t sampleRate = 0;
    // VoxOneBT's own advertised name from BT_NAME, distinct from peerName.
    const char* btName = nullptr;
};
inline SourceId displaySourceId(DisplaySourceKind kind) {
    switch (kind) {
        case DisplaySourceKind::Bluetooth: return SourceId::Bluetooth;
        case DisplaySourceKind::HomeAssistant: return SourceId::HomeAssistant;
        case DisplaySourceKind::Dlna: return SourceId::Dlna;
        case DisplaySourceKind::Local: return SourceId::Local;
        case DisplaySourceKind::Radio: return SourceId::Web;
    }
    return SourceId::Web;
}
inline bool displayMediaContentActive(DisplayPlaybackState playback) {
    return playback == DisplayPlaybackState::Playing ||
           playback == DisplayPlaybackState::Paused;
}
inline const char* displayPlayerStationText(const DisplaySourceView& source,
                                            const char* radioStationName) {
    if (source.playback == DisplayPlaybackState::Error &&
        (source.kind == DisplaySourceKind::Dlna ||
         source.kind == DisplaySourceKind::Local))
        return source.peerName && source.peerName[0]
            ? source.peerName : "Błąd źródła";
    if (source.kind == DisplaySourceKind::Bluetooth && source.connected)
        return source.peerName && source.peerName[0] ? source.peerName : "Bluetooth";
    const char* fallback = sourcePlayerIdleLabel(displaySourceId(source.kind));
    if (!displayMediaContentActive(source.playback)) return fallback;
    if (source.kind == DisplaySourceKind::Radio)
        return radioStationName && radioStationName[0] ? radioStationName : fallback;
    if (source.kind == DisplaySourceKind::HomeAssistant ||
        source.kind == DisplaySourceKind::Dlna ||
        source.kind == DisplaySourceKind::Local)
        return source.title && source.title[0] ? source.title : fallback;
    return fallback;
}
inline const char* displayPlayerArtistText(const DisplaySourceView& source) {
    const char* btName = source.btName ? source.btName : "";
    if (source.kind == DisplaySourceKind::Bluetooth)
        return source.connected ? (source.artist ? source.artist : "") : btName;
    if (!displayMediaContentActive(source.playback))
        return "";
    if (source.artist && source.artist[0]) return source.artist;
    return "";
}
inline const char* displayPlayerTitleText(const DisplaySourceView& source) {
    if (source.kind == DisplaySourceKind::Bluetooth)
        return source.connected && source.title ? source.title : "";
    return displayMediaContentActive(source.playback) && source.title
               ? source.title : "";
}
inline bool displaySourceVuVisible(const DisplaySourceView& source) {
    return source.playback == DisplayPlaybackState::Playing ||
           (source.kind == DisplaySourceKind::Bluetooth &&
            source.playback == DisplayPlaybackState::Paused);
}
inline bool displayVuUnlocked(bool enabled, bool sourceVisible,
                              uint8_t userVolume) {
    (void)userVolume;
    return enabled && sourceVisible;
}
// Optional Source Manager view. Strings must stay valid until this call returns.
extern bool getDisplaySourceView(DisplaySourceView& view) __attribute__((weak));

#if DSP_MODEL==DSP_DUMMY
#define DUMMYDISPLAY
#endif

#ifndef DUMMYDISPLAY
class ScrollWidget;
class UnifiedCarouselWidget;
class BitrateWidget;
class FillWidget;
class SliderWidget;
class Pager;
class Page;
class VuWidget;
class NumWidget;
class ClockWidget;
class TextWidget;
class UiMenuWidget;
class SourceStatusWidget;
#if VOXONE_DISPLAY_COMPILES_ST7796
class St7796VolumeWidget;
class St7796UpdateProgressWidget;
class St7796BluetoothWidget;
class St7796LabelFrameWidget;
class St7796SourceWidget;
class St7796PlaybackIconWidget;
#endif
#if VOXONE_DISPLAY_COMPILES_SMALL_OLED
class Oled128x64UpdateProgressWidget;
class Oled128x32BtTransportWidget;
#endif
    
class Display {
  public:
    Display() {};
    ~Display();
    displayMode_e mode() const { return uiState.mode(); }
    void init();
    bool initSecurityRecovery();
    void serviceSecurityRecovery();
    void loop();
    void _start();
    void configureRuntime(bool enabled) { _runtimeEnabled = enabled; }
    bool active() const { return _runtimeEnabled; }
    bool playerPageVisible() const;
    bool supportsBluetoothTransportView() const;
    bool ready() { return !_runtimeEnabled || _bootStep==2; }
    void resetQueue();
    void putRequest(displayRequestType_e type, int payload=0);
    void queueModeRender(displayMode_e mode);
    void flip();
    void invert();
    bool deepsleep();
    void wakeup();
    void beginShutdownSequence();
    void cancelShutdownSequence();
    bool shutdownSequenceComplete() const;
    void setContrast();
    void lock()   { _locked=true; }
    void unlock() { _locked=false; }
    uint16_t width();
    uint16_t height();
  private:
    ScrollWidget *_meta = nullptr;
    ScrollWidget *_title1 = nullptr;
    ScrollWidget *_title2 = nullptr;
    UnifiedCarouselWidget *_stationCarousel = nullptr;
    UnifiedCarouselWidget *_volumeCarousel = nullptr;
    Page *_volumePage = nullptr;
    Page *_ssd1322BtTransportPage = nullptr;
    UnifiedCarouselWidget *_ssd1322BtTransportCarousel = nullptr;
    char _btShownStation[170]{};
    char _btShownArtist[170]{};
    char _btShownTitle[170]{};
    DisplayPlaybackState _btShownPlayback = DisplayPlaybackState::None;
    bool _btViewDirty = true;
    char _volumeShownIp[48]{};
    uint8_t _volumeShownPercent = 255;
    bool _volumeShownMuted = false;
    bool _volumeShownLine = false;
    BitrateWidget *_fullbitrate = nullptr;
    FillWidget *_metabackground = nullptr;
    SliderWidget *_volbar = nullptr;
    Pager *_pager = nullptr;
    Page *_footer = nullptr;
    VuWidget *_vuwidget = nullptr;
    NumWidget *_nums = nullptr;
    ClockWidget *_clock = nullptr;
    Page *_boot = nullptr;
    Page *_shutdownPage = nullptr;
    Page *_menuPage = nullptr;
    UiMenuWidget *_menuWidget = nullptr;
    SourceStatusWidget *_sourceStatus = nullptr;
    TextWidget *_bootstring = nullptr, *_volip = nullptr, *_voltxt = nullptr;
    TextWidget *_rssi = nullptr, *_bitrate = nullptr;
#if VOXONE_DISPLAY_COMPILES_ST7796
    TextWidget *_btTransportPlayback = nullptr;
    St7796PlaybackIconWidget *_st7796Playback = nullptr;
    St7796VolumeWidget *_st7796Volume = nullptr;
    St7796BluetoothWidget *_st7796BluetoothIcon = nullptr;
    St7796SourceWidget *_st7796Source = nullptr;
    St7796LabelFrameWidget *_st7796Eq = nullptr;
    St7796LabelFrameWidget *_st7796Loud = nullptr, *_st7796Mode = nullptr;
    ScrollWidget *_btTransportArtist = nullptr, *_btTransportTitle = nullptr;
    Page *_btTransportPage = nullptr;
    Page *_st7796UpdatePage = nullptr;
    TextWidget *_st7796UpdateTarget = nullptr, *_st7796UpdatePercent = nullptr;
    TextWidget *_st7796UpdateActivity = nullptr;
    St7796UpdateProgressWidget *_st7796UpdateBar = nullptr;
#endif
#if VOXONE_DISPLAY_COMPILES_SMALL_OLED
    ScrollWidget *_oledBtTransportArtist = nullptr;
    ScrollWidget *_oledBtTransportTitle = nullptr;
    TextWidget *_oledBtTransportPlayback = nullptr;
    Oled128x32BtTransportWidget *_oled128x32BtTransport = nullptr;
    Page *_oledBtTransportPage = nullptr;
    Page *_oled128x64UpdatePage = nullptr;
    TextWidget *_oled128x64UpdateTarget = nullptr, *_oled128x64UpdatePercent = nullptr;
    TextWidget *_oled128x64UpdateActivity = nullptr;
    Oled128x64UpdateProgressWidget *_oled128x64UpdateBar = nullptr;
#endif
    bool _locked = false;
    bool _runtimeEnabled = true;
    bool _securityRecoveryOnly = false;
    volatile bool _volumePending = false;
    volatile bool _volumeModePending = false;
    uint32_t _lastVolumeDraw = 0;
    uint8_t _bootStep;
    displayMode_e _renderedMode = PLAYER;
    enum class ShutdownVisualState : uint8_t {
      Idle,
      Requested,
      Showing,
      Complete,
      CancelRequested
    };
    std::atomic<ShutdownVisualState> _shutdownVisual{
        ShutdownVisualState::Idle};
    voxone::shutdown_sequence::Timeline _shutdownTimeline;
    UpdateDisplayProgressState _updateDisplayProgress;
    uint32_t _updateDisplayRevision = 0;
    uint32_t _updateDisplayAcquisition = 0;
    void _updateUpdateScreen(const UpdateProgressSnapshot& snapshot);
    void _time(bool redraw = false);
    void _removeBootPage();
    void _apScreen();
    void _renderMode(displayMode_e newmode);
    void _drawPlaylist();
    void _volume();
    void _drawVolume(bool force = false);
    void _drawSsd1322BtTransport();
    void _title();
    void _station();
    void _drawNextStationNum(uint16_t num);
    void _createDspTask();
    void _showDialog(const char *title);
    void _buildPager();
    void _bootScreen();
    void _startShutdownSequence(uint32_t nowMs);
    void _serviceShutdownSequence(uint32_t nowMs);
    void _removeShutdownPage();
    void _layoutChange(bool played);
    void _setVuVisibility(bool sourceVisible);
    void _setRSSI(int rssi);
    void _playerScrollBind();
    void _playerScrollEnter(uint32_t nowMs);
    void _playerScrollLeave();
    void _playerScrollTick(uint32_t nowMs);
    void _playerScrollRefresh(uint32_t nowMs);
    bool _playerScrollCoreEnabled() const;
    voxone::display_scroll::PlayerScrollRuntime _playerScrollRuntime;
    bool _playerScrollReady = false;
    uint32_t _playerScrollConfigRevision = 0xffffffffu;
#if VOXONE_DISPLAY_COMPILES_ST7796
    void _updatePlaybackStatus();
    bool _yamahaTftActive() const;
    void render_yamaha_tft(bool bootHandoff = false);
    uint32_t _yamahaTopSignature = 0;
    uint32_t _yamahaStationSignature = 0;
    uint32_t _yamahaMetadataSignature = 0;
    uint32_t _yamahaVolumeSignature = 0;
    bool _yamahaDrawn = false;
    bool _yamahaWasActive = false;
#endif
#if VOXONE_DISPLAY_COMPILES_ST7796
    St7796PlayerScroll _st7796Scroll;
    bool _st7796PlayerReady = false;
    void _st7796ScrollTextChanged(uint8_t row);
    void _st7796ScrollTick();
    void _st7796ScrollMode(bool playerMode);
#endif
};

#else

class Display {
  public:
    Display() {};
    displayMode_e mode() const { return uiState.mode(); }
    void configureRuntime(bool enabled) { (void)enabled; }
    bool active() const { return false; }
    void init();
    bool initSecurityRecovery() { return false; }
    void serviceSecurityRecovery() {}
    void _start();
    void putRequest(displayRequestType_e type, int payload=0);
    void queueModeRender(displayMode_e mode) {}
    void loop(){}
    bool ready() { return true; }
    void resetQueue(){}
    void centerText(const char* text, uint8_t y, uint16_t fg, uint16_t bg){}
    void rightText(const char* text, uint8_t y, uint16_t fg, uint16_t bg){}
    void flip(){}
    void invert(){}
    void setContrast(){}
    bool deepsleep(){return true;}
    void wakeup(){}
    void beginShutdownSequence() {}
    void cancelShutdownSequence() {}
    bool shutdownSequenceComplete() const { return true; }
    void printPLitem(uint8_t pos, const char* item){}
    void lock()   {}
    void unlock() {}
    uint16_t width(){ return 0; }
    uint16_t height(){ return 0; }
  private:
    void _createDspTask();
};

#endif

extern Display display;
uint32_t displayTaskStackHighWaterMark();


#endif
