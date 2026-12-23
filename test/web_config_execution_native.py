#!/usr/bin/env python3
"""Execute production WS/REST admission, authorization, consumer and dispatcher.

FreeRTOS queues, client transport, clock and NVS backend are controlled fakes.
No ESP32, real NVS or audio is claimed. Config's actual Tone/Balance/startup,
HA/theme/power methods, Hardware NVS adapter and saveValue template are included;
other device-only setters are adapters. The REST policy/session adapter is fake
(tested separately natively). NVS calls model a single atomic blob commit.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]

PREFIX = r'''
#include "src/core/web_config_command.h"
#include "src/core/rest_config_operation.h"
#include "src/hardware/runtime_hardware_web.h"
#include "src/core/configuration_mutation.h"
#include "src/core/tft_theme_config.h"
#include "src/core/power_mode_config.h"
#include "src/core/web_tone_command.h"
#include "src/core/websocket_command.h"
#include "src/core/audio_balance.h"
#include "src/core/line_out_config.h"
#include "src/core/ui_timeout_config.h"
#include "src/core/display_scroll.h"
#include "src/core/commandhandler.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <deque>
#include <string>
#include <vector>
#include <iostream>
#include <memory>
#define VOXONE_INCLUDE_DSP 0
#define VOXONE_HAS_BT 0
#define VOXONE_PIN_MAP_COMPLETE 0
using TickType_t = unsigned;
constexpr int pdTRUE=1, WS_CONNECTED=1, WS_TEXT=1;
static bool callback=false, storageOk=true, securityBusy=false, updateLocked=false;
static bool sessionValid=true;
static uint32_t generation=1;
static std::vector<std::string> writes, replies, commands;
static std::string currentCommand;
static unsigned nextCount=0, prevCount=0, pauseCount=0;
static bool transportAccepted=true;
static bool commit() {
  assert(!callback); // A regression that persists from onWsMessage aborts here.
  writes.push_back(currentCommand);
  return storageOk;
}
struct Queue {
  size_t size, capacity;
  std::deque<std::vector<unsigned char>> entries;
};
using QueueHandle_t=Queue*;
static int xQueueSend(Queue* q,const void* p,unsigned wait) {
  assert(wait==0);
  if(q->entries.size()==q->capacity) return 0;
  const auto* bytes=static_cast<const unsigned char*>(p);
  q->entries.emplace_back(bytes,bytes+q->size); return 1;
}
static int xQueuePeek(Queue* q,void* p,unsigned wait) {
  assert(wait==0); if(q->entries.empty()) return 0;
  memcpy(p,q->entries.front().data(),q->size); return 1;
}
static int xQueueReceive(Queue* q,void* p,unsigned wait) {
  if(!xQueuePeek(q,p,wait)) return 0;
  q->entries.pop_front(); return 1;
}
using SemaphoreHandle_t=bool*;
static bool mutationHeld=false;
static int xSemaphoreTake(bool* held,unsigned wait) {
  assert(wait==0); if(*held) return 0; *held=true; return 1;
}
static void xSemaphoreGive(bool* held) { assert(*held); *held=false; }
static uint32_t testNow=100;
static uint32_t millis(){return testNow;}
static bool systemRestartPending(){return false;}
static uint32_t esp_random(){static uint32_t n=1;return n++;}
namespace voxone { namespace security {
struct SecuritySessionBinding { uint32_t securityGeneration=1; int mode=1; uint8_t tokenHash[32]={}; };
static bool securityHttpEnforcementEnabled(){return true;}
static bool securityWebSocketCommandAllowed(const char*){return true;}
struct Sessions {
  bool bind(const char*,uint32_t,SecuritySessionBinding& b) {
    b.securityGeneration=generation;return sessionValid;
  }
  bool validateBinding(const SecuritySessionBinding& b,uint32_t,bool) {
    return sessionValid && b.securityGeneration==generation;
  }
};
static Sessions& deviceSecuritySessionService(){static Sessions s;return s;}
constexpr size_t kSecuritySessionTokenBufferSize=33;
} }
struct SecurityRuntimeLock {
  SecurityRuntimeLock(bool,unsigned){}
  bool locked()const{return !securityBusy;}
};
struct AsyncWebSocketClient {
  bool connected=true;
  voxone::security::SecuritySessionBinding binding;
  uint32_t id()const{return 7;}
  int status()const{return connected?WS_CONNECTED:0;}
};
static AsyncWebSocketClient client;
static auto webSocketBinding(AsyncWebSocketClient* c)
 -> voxone::security::SecuritySessionBinding* {return &c->binding;}
struct Socket {
  template<class F> void forEachClient(F f){f(&client);}
  void close(uint32_t,int,const char*){client.connected=false;}
} websocket;
enum class WebSocketAuthorization { Authorized, Denied, Busy };
static bool securityWebSocketText(uint32_t,const char* p){
  if(securityBusy)return false;
  replies.emplace_back(p);return true;
}
static void scheduleOverloadRejection(uint32_t){replies.push_back("overload");}
struct AwsFrameInfo { bool final=true; size_t index=0,len=0; int opcode=WS_TEXT; };
enum { VOLUME, BALANCE, EQUALIZER, GETSCREEN, GETSYSTEM, GETINDEX, NRSSI, WEBSTATUS,
       RESETIDLE, CLEAR, PLAYER, MENU, SHOWVUMETER, DRAWVOL, PR_PLAY, PR_STOP };
static int currentUiMode = PLAYER;
static int armedMenuTimeout = -1;
struct UiStateStub { int mode() const { return currentUiMode; } } uiState;
static void armUiReturnTimeout(uint32_t seconds) { armedMenuTimeout = seconds; }
enum { STARTUP_LAST=0, STARTUP_FIXED=1 };
struct NetServer {
  char _wscmd[32]={},_wsval[128]={};
  void onWsMessage(void*,const uint8_t*,size_t,uint32_t);
  void serviceScrollSettings();
  void requestOnChange(int,int){replies.push_back("snapshot");}
} netserver;
static bool updateLockActive(){return updateLocked;}
struct { bool blocksRequests(){return updateLocked;} } systemOperationState;
static std::atomic<bool> updateNetworkQuiescing{false};
static void requestSystemRestart(){}
static void transitionUiMode(int){}
struct {void putRequest(int){} void flip(){} } display;
static UiTimeoutSettings timeoutSettings;
const UiTimeoutSettings& uiTimeoutConfig(){return timeoutSettings;}
bool uiTimeoutSave(const UiTimeoutSettings& s){if(!commit())return false;timeoutSettings=s;return true;}
static bool sourceManagerSourceAvailable(SourceId){return true;}
static bool sourceManagerRequestSource(SourceId){return true;}
static SourceId sourceManagerActiveSource(){return SourceId::Web;}
namespace voxone { namespace folder_playback {
enum class Command { Play };
static bool command(SourceId,Command){return transportAccepted;}
} }
enum class WebTransportAction { RadioPrevious,RadioToggle,RadioNext };
static WebTransportAction webTransportAction(bool,const char* s){return !strcmp(s,"prev")?WebTransportAction::RadioPrevious:WebTransportAction::RadioNext;}
namespace voxone { namespace source_media {
struct RequestStorage {int view(){return 0;}};
static bool parseRequest(const char*,size_t,RequestStorage&){return true;}
} namespace config_format { enum class ConfigStorageMode {V7}; } }
struct Player {
  struct Request {int type,payload;};
  bool sendCommand(Request){return transportAccepted;}
  bool prev(){++prevCount;return transportAccepted;} bool next(){++nextCount;return transportAccepted;} bool toggle(){return transportAccepted;}
  bool requestSourceMedia(int){return transportAccepted;}
  bool pauseSourceMedia(){++pauseCount;return transportAccepted;}
  void setUserVol(uint8_t){assert(!callback);}
  void setMuted(bool){assert(!callback);}
  void requestMaximumVolume(uint8_t){}
  void setTone(int,int,int){} void setBalance(int){}
  void applyCurrentVolume(){}
} player;
struct Config {
  struct Store {
    char haName[33]{};
    TftTheme tftTheme=THEME_DEFAULT;
    PowerMode powerMode=MODE_SOFT_STANDBY;
    int8_t bass=0,middle=0,trebble=0,balance=0;
    uint8_t startupMode=0,startupFixedVolume=0;
    bool flipscreen=false,haDiscoveryEnabled=false;
    uint16_t timeSyncInterval=1,timeSyncIntervalRTC=1;
    bool lineOutEnabled=false,vumeter=false;
    uint8_t lineOutVolume=100,maximumVolume=100,reservedWeather[79]={};
  } store;
  SourceId configuredStartup=SourceId::Web;
  struct Storage {
    bool dirty_=false;
    template<class T> void update(T& f,T v,bool force=false){dirty_|=force||f!=v;f=v;}
    bool dirty()const{return dirty_;}
    void markDirty(){dirty_=true;}
    voxone::config_format::ConfigStorageMode mode(){return voxone::config_format::ConfigStorageMode::V7;}
  } _storage;
  struct WriteLock {WriteLock(void*){assert(!callback);}};
  void* _persistMutex=nullptr;
  bool _startupReadOnly=false;
  struct Pending {bool value=false;void store(bool v,std::memory_order){value=v;}} _pendingConfigSave;
  void _publishRuntimeLocked(){}
  bool persistV7(){bool ok=commit();if(ok)_storage.dirty_=false;return ok;}
  static int8_t clampTone(int8_t v){return std::max(-6,std::min(6,int(v)));}
  static int8_t clampBalance(int8_t v){return std::max(-16,std::min(16,int(v)));}
  struct Runtime {int8_t bass,middle,treble; PowerMode powerMode;};
  Runtime runtimeSnapshot(){return {store.bass,store.middle,store.trebble,store.powerMode};}
  bool setTone(int8_t,int8_t,int8_t);
  bool setHaName(const char*);
  bool setTftTheme(TftTheme);
  bool setPowerMode(PowerMode);
  bool setBalance(int8_t);
  bool setStartupMode(uint8_t);
  bool setStartupSource(SourceId source){configuredStartup=source;return commit();}
  bool setStartupFixedVolume(uint8_t);
  bool setEncoderUiReversed(bool){return commit();}
  bool setMaximumVolume(uint8_t){return commit();}
  bool setLineOutEnabled(bool,bool now=false);
  bool setLineOutVolume(uint8_t,bool now=false);
  bool setVuMeter(bool,bool now=false);
  void setRuntimeBrightness(uint8_t){assert(!callback);}
  bool setBrightness(bool){return commit();}
  uint16_t lastStation(){return 1;}
  uint16_t playlistLength(){return 4;}
'''

MIDDLE = r'''
} config;
CommandHandler cmd;
// GET metadata only. No actuator API is exposed to this harness.
struct PowerManager {
  enum class BtStandbyOutcome { NotRequired };
  bool asleep=false;
  bool pendingWake=false;
  bool standby(){return asleep;}
  BtStandbyOutcome btStandbyOutcome() const { return BtStandbyOutcome::NotRequired; }
  static const char* btStandbyOutcomeName(BtStandbyOutcome) { return "not_required"; }
  bool requestWake(){if(!asleep)return false;pendingWake=true;return true;}
  void serviceWake(){if(pendingWake){asleep=false;pendingWake=false;}}
  bool controlCommandsAllowed() const {return !asleep;}
} powerManager;
// Execute the unmodified production NVS adapter with failure injection at
// open/set/commit. This models the NVS API, not physical flash/power failure.
using esp_err_t=int;
using nvs_handle_t=int;
constexpr int ESP_OK=0, ESP_ERR_NVS_NOT_FOUND=1, NVS_READONLY=0, NVS_READWRITE=1;
static int nvsFailure=0;
static unsigned nvsAttempts=0;
static std::vector<uint8_t> nvsStored,nvsStaged;
static int nvs_open(const char* ns,int mode,int* h){
  assert(std::string(ns)=="voxhw");*h=1;
  if(mode==NVS_READWRITE){assert(!callback);++nvsAttempts;if(nvsFailure==1)return 2;}
  else if(nvsStored.empty())return ESP_ERR_NVS_NOT_FOUND;
  nvsStaged=nvsStored;return ESP_OK;
}
static int nvs_get_blob(int,const char*,void* out,size_t* size){
  if(nvsStored.empty())return ESP_ERR_NVS_NOT_FOUND;
  if(out){assert(*size>=nvsStored.size());memcpy(out,nvsStored.data(),nvsStored.size());}
  *size=nvsStored.size();return ESP_OK;
}
static int nvs_set_blob(int,const char* key,const void* data,size_t size){
  assert(!callback && std::string(key)=="selection" && size==10);
  if(nvsFailure==2)return 2;
  const auto* bytes=static_cast<const uint8_t*>(data);nvsStaged.assign(bytes,bytes+size);return ESP_OK;
}
static int nvs_commit(int){
  assert(!callback);if(nvsFailure==3)return 2;
  if(!commit())return 2;
  nvsStored=nvsStaged;return ESP_OK;
}
static int nvs_erase_key(int,const char*){nvsStaged.clear();return ESP_OK;}
static void nvs_close(int){nvsStaged.clear();}
struct Param {std::string data; const std::string& value()const{return data;}};
struct AsyncWebServerRequest {
  Param parameter;
  Param hardwareDisplay{"none"},hardwareInput{"ec11"},hardwareAudio{"none"};
  bool has=true,allowed=true;
  int status=0;
  std::string body;
  bool hasParam(const char*,bool=false){return has;}
  Param* getParam(const char* name,bool=false){
    if(!strcmp(name,"display"))return &hardwareDisplay;
    if(!strcmp(name,"input"))return &hardwareInput;
    if(!strcmp(name,"audio"))return &hardwareAudio;
    return &parameter;
  }
};
static bool deviceApiAuthorized(AsyncWebServerRequest*){return true;}
struct Decision{bool allowed;int httpStatus;};
static Decision authorizeHttpRequest(AsyncWebServerRequest* r){return {r->allowed,r->allowed?200:403};}
static bool requestSessionToken(AsyncWebServerRequest*,char*){return false;}
static void stationsReply(AsyncWebServerRequest* r,int status,const char* body){r->status=status;r->body=body;}
using String=std::string;
namespace voxone { namespace display_scroll {
ScrollSettingsWebView currentScrollSettingsWebView(){
  ScrollSettingsWebView v{};v.canScrollSettings=true;v.scrollCoreActive=true;return v;
}
ScrollSettingsApplyResult applyPersistentScrollSettings(const ScrollSettings&,bool active){
  bool ok=commit();
  return {ok?ScrollSettingsApplyStatus::Applied:ScrollSettingsApplyStatus::StorageCommitFailed,
          ok,ok,ok,active};
}
} }
'''

TESTS = r'''
static void send(const std::string& s){
  AwsFrameInfo frame;frame.len=s.size();callback=true;
  netserver.onWsMessage(&frame,reinterpret_cast<const uint8_t*>(s.data()),s.size(),7);
  callback=false;
}
static void reset(){
  toneCommandQueue->entries.clear();scrollSettingsCommandQueue->entries.clear();
  writes.clear();replies.clear();config=Config{};mutationHeld=false;
  securityBusy=false;sessionValid=true;generation=1;client=AsyncWebSocketClient{};
  storageOk=true;updateLocked=false;
  powerManager=PowerManager{};
  restConfigOperations=decltype(restConfigOperations){};testNow=100;
  nvsFailure=0;nvsAttempts=0;nvsStored.clear();nvsStaged.clear();
  pauseCount=0;transportAccepted=true;
  voxone::hardware::loadRuntimeHardwareConfig();
}
static void step(const char* name){currentCommand=name;netserver.serviceScrollSettings();}
static bool replyHas(const char* s){
  for(const auto& r:replies)if(r.find(s)!=std::string::npos)return true;
  return false;
}
int main(){
  Queue tone{sizeof(QueuedToneCommand),4,{}},scroll{sizeof(QueuedScrollSettingsCommand),4,{}};
  toneCommandQueue=&tone;scrollSettingsCommandQueue=&scroll;
  // Production WebSocket callback must pass PAUSE through its immediate
  // dispatcher to CommandHandler; an allowlist entry alone is insufficient.
  reset();send("pause=1");assert(pauseCount==1 && !replyHas("command_rejected"));
  reset();transportAccepted=false;send("pause=1");
  assert(pauseCount==1 && replyHas("command_rejected"));
  // Every ordinary setting goes through the actual callback and dispatcher.
  const char* settings[]={"balance=-4","startupmode=1","startupfixedvolume=42",
    "startupsource=ha",
    "dim=60","encoderuireversed=1","stationlisttimeout=20","bttransporttimeout=30",
    "menutimeout=25",
    "flipscreen=1","timeint=60","timeintrtc=24","hadiscovery=1",
    "lineoutenabled=1","vumeter=1","maximumvolume=80"};
  for(const char* s:settings){reset();send(s);assert(writes.empty());step(s);
    assert(writes.size()==1);assert(replyHas("\"saved\""));}
  reset();send("startupsource=invalid");
  assert(writes.empty() && tone.entries.empty());
  reset();powerManager.asleep=true;send("wake=");
  assert(powerManager.asleep && powerManager.pendingWake && writes.empty());
  powerManager.serviceWake();
  assert(!powerManager.asleep);
  reset();currentUiMode=MENU;send("menutimeout=0");step("menutimeout=0");
  assert(armedMenuTimeout==0 && timeoutSettings.menuSeconds==0);
  currentUiMode=PLAYER;
  reset();send("vol100=42");send("mute=1");step("vol100");step("mute");
  assert(writes.empty());assert(replyHas("\"applied\""));
  reset();assert(config.setLineOutEnabled(true));assert(!config.setLineOutVolume(42));
  assert(config.setVuMeter(true));assert(writes.empty());assert(config._pendingConfigSave.value);
  reset();send("lineoutvolume=42");step("lineoutvolume");
  assert(writes.empty() && !replyHas("\"saved\""));
  reset();send("bass=3");send("balance=4");send("tone=-2,1,2");send("treble=5");
  assert(writes.empty());
  step("bass");step("balance");step("tone");step("treble");
  assert((writes==std::vector<std::string>{"bass","balance","tone","treble"}));
  assert(config.store.bass==-2 && config.store.middle==1 && config.store.trebble==5);
  // Real queue admission and bounded capacity; the fifth request is not saved.
  reset();for(int i=0;i<4;++i)send("bass=1");send("balance=2");
  assert(tone.entries.size()==4);assert(replyHas("\"busy\""));assert(writes.empty());
  reset();mutationHeld=true;send("balance=1");assert(replyHas("\"busy\""));
  assert(tone.entries.empty());mutationHeld=false;
  // NVS error follows actual Config::saveValue / setter return paths.
  for(const char* s:{"bass=2","balance=3","startupmode=1","startupfixedvolume=3",
                     "stationlisttimeout=12","menutimeout=30","flipscreen=1","timeint=30",
                     "lineoutenabled=1","vumeter=1"}){
    reset();storageOk=false;send(s);step(s);
    assert(replyHas("storage_failed"));assert(!replyHas("\"saved\""));
    assert(!replyHas("snapshot"));
    storageOk=true;replies.clear();send(s);step(s);
    assert(replyHas("\"saved\""));assert(writes.size()==2);
  }
  reset();send("balance=2");sessionValid=false;step("expired");
  assert(writes.empty() && tone.entries.empty() && !client.connected);
  reset();send("balance=2");++generation;step("revoked");assert(writes.empty());
  reset();send("balance=2");client.binding.tokenHash[0]=1;step("rebound");assert(writes.empty());
  reset();send("balance=2");client.connected=false;step("disconnected");assert(writes.empty());
  reset();send("balance=2");securityBusy=true;step("busy");
  assert(writes.empty() && tone.entries.size()==1);
  securityBusy=false;step("balance");assert(writes.size()==1);
  reset();securityBusy=true;send("balance=2");assert(tone.entries.empty());
  assert(replyHas("overload"));
  reset();sessionValid=false;send("balance=2");assert(tone.entries.empty());
  assert(!client.connected);
  reset();send("balance=2");updateLocked=true;step("locked");
  assert(writes.empty() && tone.entries.size()==1);updateLocked=false;step("balance");
  // Existing scroll and tone queues share admission order, across wraparound.
  reset();configurationCommandSequence=0xfffffffeU;
  send("bass=1");
  const auto settingsValue=voxone::display_scroll::defaultScrollSettings();
  send("scrollsettings=true,normal,1000");
  assert(scroll.entries.size()==1);
  send("balance=2");step("bass");step("scroll");step("balance");
  assert((writes==std::vector<std::string>{"bass","scroll","balance"}));
  reset();for(int i=0;i<4;++i)assert(enqueueScrollSettingsCommand(7,settingsValue)==ScrollCommandQueueStatus::Queued);
  assert(enqueueScrollSettingsCommand(7,settingsValue)==ScrollCommandQueueStatus::Busy);
  reset();send("next=1");send("prev=1");assert(nextCount==1 && prevCount==1);
  for(const char* command:{"next=1","prev=1","start=1","stop=1","toggle=1","playstation=1","webtransport=next"}){
    reset();transportAccepted=false;send(command);assert(replyHas("command_rejected"));
    transportAccepted=true;
  }
  send("getscreen=1");assert(replyHas("snapshot"));assert(writes.empty());
  reset();for(const char* s:{"balance=17","timeint=0","startupmode=3","dim=abc"})send(s);
  assert(tone.entries.empty());assert(replyHas("invalid"));
  voxone::web_config::Command parsed{};
  assert(voxone::web_config::parse("dim","999",parsed)==voxone::web_config::Parse::Ok);
  assert(std::string(parsed.value)=="100");
  assert(voxone::web_config::parse("timeint","999999999999999999999999",parsed)==voxone::web_config::Parse::Invalid);
  // Real REST handlers -> same FIFO consumer -> real setters. HTTP transport
  // and authorization adapter are fakes; policy/session have native tests.
  reset();AsyncWebServerRequest post;post.parameter.data="Kitchen";
  callback=true;handleHaSettingsSave(&post);callback=false;
  assert(post.status==202 && writes.empty());
  const auto* op=restConfigOperations.find(tone.entries.empty()?0:1);
  assert(op);std::string id=op->id;
  AsyncWebServerRequest get;get.parameter.data=id;
  handleConfigOperationRead(&get);assert(get.status==200 && get.body.find("pending")!=std::string::npos);
  step("rest-ha");assert(writes.size()==1 && std::string(config.store.haName)=="Kitchen");
  handleConfigOperationRead(&get);assert(get.body.find("saved")!=std::string::npos);
  testNow+=voxone::rest_config::kRetentionMs;step("idle-expiry");
  assert(!restConfigOperations.find(1));
  reset();post.parameter.data="yamaha";
  callback=true;handleDisplayThemeSave(&post);callback=false;
  assert(post.status==202 && writes.empty());storageOk=false;step("rest-theme-fail");
  assert(restConfigOperations.find(1)->status==voxone::rest_config::Status::AppliedNotPersisted);
  assert(config.store.tftTheme==THEME_YAMAHA);
  storageOk=true;handleDisplayThemeSave(&post);step("rest-theme-retry");
  assert(writes.size()==2 && restConfigOperations.find(2)->status==voxone::rest_config::Status::Saved);
  reset();post.parameter.data="Retry";storageOk=false;handleHaSettingsSave(&post);step("ha-fail");
  handleHaSettingsSave(&post);step("ha-fail-again");assert(writes.size()==2);
  assert(restConfigOperations.find(2)->status==voxone::rest_config::Status::AppliedNotPersisted);
  storageOk=true;handleHaSettingsSave(&post);step("ha-retry");assert(writes.size()==3);
  handleHaSettingsSave(&post);step("ha-noop");assert(writes.size()==3);
  assert(restConfigOperations.find(4)->status==voxone::rest_config::Status::Saved);
  reset();post.parameter.data="Queued";for(int i=0;i<4;++i)send("bass=1");
  handleHaSettingsSave(&post);assert(post.status==503 && !restConfigOperations.find(1));
  reset();for(int i=0;i<4;++i)handleHaSettingsSave(&post);
  handleHaSettingsSave(&post);assert(post.status==503);
  reset();handleHaSettingsSave(&post);sessionValid=false;step("expired");
  assert(writes.empty() && restConfigOperations.find(1)->status==voxone::rest_config::Status::Cancelled);
  reset();handleHaSettingsSave(&post);++generation;step("revoked");assert(writes.empty());
  reset();handleHaSettingsSave(&post);id=restConfigOperations.find(1)->id;
  get.parameter.data=id;++generation;handleConfigOperationRead(&get);assert(get.status==404);
  reset();post.has=false;handleHaSettingsSave(&post);assert(post.status==400 && tone.entries.empty());post.has=true;
  reset();post.parameter.data=std::string(33,'x');handleHaSettingsSave(&post);assert(post.status==400);
  reset();post.parameter.data="invalid";handleDisplayThemeSave(&post);assert(post.status==400);
  reset();post.parameter.data="Queued";handleHaSettingsSave(&post);securityBusy=true;step("busy");
  assert(writes.empty() && tone.entries.size()==1);securityBusy=false;step("ha");assert(writes.size()==1);
  reset();handleHaSettingsSave(&post);
  {voxone::configuration_mutation::Lease busy(voxone::configuration_mutation::deviceCoordinator(),
       voxone::configuration_mutation::Owner::ConfigBackup);
   step("busy");assert(writes.empty() && tone.entries.size()==1);}
  step("ha");assert(writes.size()==1);
  reset();post.allowed=false;handleHaSettingsSave(&post);assert(post.status==403 && tone.entries.empty());post.allowed=true;
  reset();{AsyncWebServerRequest disconnected;disconnected.parameter.data="Detached";
    handleHaSettingsSave(&disconnected);assert(disconnected.status==202);}
  // Request and its input buffer destroyed before execution (ASan use-after-scope).
  step("disconnected");assert(writes.size()==1);
  reset();post.parameter.data="Timeout";handleHaSettingsSave(&post);testNow+=30000;step("timeout");
  assert(writes.empty() && restConfigOperations.find(1)->status==voxone::rest_config::Status::Cancelled);
  reset();configurationCommandSequence=0xfffffffeU;send("bass=2");
  handleHaSettingsSave(&post);send("scrollsettings=true,normal,1000");send("balance=2");
  step("bass");step("rest");step("scroll");step("balance");
  assert((writes==std::vector<std::string>{"bass","rest","scroll","balance"}));
  // Production power POST -> shared FIFO -> actual Config setter, never NVS in callback.
  // A legacy stored HARD_POWER byte (pre-normalization record) lets a
  // SOFT_STANDBY save be observable; L0 has no power-module output.
  for(const char* mode:{"soft_standby"}) {
    reset();config.store.powerMode=MODE_HARD_POWER;post.parameter.data=mode;
    callback=true;handlePowerSettingsSave(&post);callback=false;
    assert(post.status==202 && writes.empty());
    get.parameter.data=restConfigOperations.find(1)->id;
    handleConfigOperationRead(&get);assert(get.body.find("pending")!=std::string::npos);
    step("power");handleConfigOperationRead(&get);
    assert(get.body.find("saved")!=std::string::npos);
    assert(std::string(voxone::power_mode::apiName(config.store.powerMode))==mode);
    callback=true;handlePowerSettingsRead(&get);callback=false;
    assert(get.status==200 && get.body==std::string("{\"mode\":\"")+mode+
      "\",\"availableModes\":[\"soft_standby\"],\"standby\":false,\"buttonPin\":42,"
      "\"relayAvailable\":false,\"btDisconnect\":\"not_required\"}");
  }
  // Modes without an implemented control path are rejected before the queue.
  for(const char* mode:{"hard_power","mute_only"}) {
    reset();post.parameter.data=mode;
    callback=true;handlePowerSettingsSave(&post);callback=false;
    assert(post.status==400 && post.body==R"({"error":"unavailable_mode"})");
    assert(!restConfigOperations.find(1) && writes.empty());
    assert(config.store.powerMode==MODE_SOFT_STANDBY);
  }
  reset();
  assert(!config.setPowerMode(MODE_HARD_POWER) && !config.setPowerMode(MODE_MUTE_ONLY));
  assert(!config.setPowerMode(static_cast<PowerMode>(99)));
  assert(config.store.powerMode==MODE_SOFT_STANDBY && writes.empty() && !config._storage.dirty());
  // A tampered queued value is re-validated by the real setter.
  reset();post.parameter.data="soft_standby";handlePowerSettingsSave(&post);
  std::strcpy(restConfigOperations.find(1)->value,"hard_power");step("power-unavailable-execution");
  assert(writes.empty() && restConfigOperations.find(1)->status==voxone::rest_config::Status::Failed);
  assert(config.store.powerMode==MODE_SOFT_STANDBY);
  reset();config.store.powerMode=MODE_HARD_POWER;post.parameter.data="soft_standby";storageOk=false;
  handlePowerSettingsSave(&post);step("power-fail");
  assert(config.store.powerMode==MODE_SOFT_STANDBY && writes.size()==1);
  get.parameter.data=restConfigOperations.find(1)->id;handleConfigOperationRead(&get);
  assert(get.body.find("applied_but_not_persisted")!=std::string::npos);
  handlePowerSettingsSave(&post);step("power-fail-again");assert(writes.size()==2);
  storageOk=true;handlePowerSettingsSave(&post);step("power-retry");assert(writes.size()==3);
  assert(restConfigOperations.find(3)->status==voxone::rest_config::Status::Saved);
  handlePowerSettingsSave(&post);step("power-noop");assert(writes.size()==3);
  reset();for(int i=0;i<4;++i)send("bass=1");handlePowerSettingsSave(&post);
  assert(post.status==503 && !restConfigOperations.find(1));
  reset();for(int i=0;i<4;++i)handlePowerSettingsSave(&post);
  handlePowerSettingsSave(&post);assert(post.status==503);
  reset();post.has=false;handlePowerSettingsSave(&post);assert(post.status==400);post.has=true;
  reset();post.parameter.data="invalid";handlePowerSettingsSave(&post);assert(post.status==400 && writes.empty());
  // Value validation (invalid/unavailable) precedes owner capture, as before;
  // the 403 path is exercised with an available mode.
  reset();post.parameter.data="soft_standby";post.allowed=false;
  handlePowerSettingsSave(&post);assert(post.status==403 && tone.entries.empty());post.allowed=true;
  reset();sessionValid=false;handlePowerSettingsSave(&post);assert(post.status==401 && tone.entries.empty());
  reset();handlePowerSettingsSave(&post);sessionValid=false;step("power-expired");
  assert(writes.empty() && restConfigOperations.find(1)->status==voxone::rest_config::Status::Cancelled);
  reset();handlePowerSettingsSave(&post);++generation;step("power-revoked");
  assert(writes.empty() && restConfigOperations.find(1)->status==voxone::rest_config::Status::Cancelled);
  get.parameter.data=restConfigOperations.find(1)->id;handleConfigOperationRead(&get);assert(get.status==404);
  reset();handlePowerSettingsSave(&post);testNow+=30000;step("power-timeout");
  assert(writes.empty() && restConfigOperations.find(1)->status==voxone::rest_config::Status::Cancelled);
  reset();config.store.powerMode=MODE_HARD_POWER;
  {AsyncWebServerRequest disconnected;disconnected.parameter.data="soft_standby";
    handlePowerSettingsSave(&disconnected);assert(disconnected.status==202);}
  step("power-detached");assert(writes.size()==1);
  reset();handlePowerSettingsSave(&post);
  std::strcpy(restConfigOperations.find(1)->value,"invalid");step("power-invalid-execution");
  assert(writes.empty() && restConfigOperations.find(1)->status==voxone::rest_config::Status::Failed);
  reset();config.store.powerMode=MODE_HARD_POWER;
  send("bass=1");post.parameter.data="Mixed";handleHaSettingsSave(&post);
  post.parameter.data="soft_standby";handlePowerSettingsSave(&post);
  post.parameter.data="yamaha";handleDisplayThemeSave(&post);
  step("tone");step("ha");step("power");step("theme");
  assert((writes==std::vector<std::string>{"tone","ha","power","theme"}));
  // Hardware: real handler, candidate validation, queue, consumer, serializer,
  // NVS adapter and RAM publication. No request survives callback scope.
  using namespace voxone::hardware;
  using voxone::rest_config::Status;
  reset();AsyncWebServerRequest hw;
  const auto original=runtimeHardwareConfig();
  callback=true;handleHardwareConfigSave(&hw);callback=false;
  assert(hw.status==202 && nvsAttempts==0 && runtimeHardwareConfig()==original);
  get.parameter.data=restConfigOperations.find(1)->id;handleConfigOperationRead(&get);
  assert(get.body.find("restartRequired")==std::string::npos);
  step("hardware");handleConfigOperationRead(&get);
  assert(nvsAttempts==1 && nvsStored.size()==10 && runtimeHardwareConfig()!=original);
  assert(get.body.find("\"status\":\"saved\"")!=std::string::npos);
  assert(get.body.find("\"restartRequired\":true")!=std::string::npos);
  assert(get.body.find("\"changed\":true")!=std::string::npos);
  RuntimeHardwareConfig decoded{};
  assert(deserializeRuntimeHardwareConfig(nvsStored.data(),nvsStored.size(),decoded)==RuntimeHardwareDecodeStatus::Valid);
  assert(decoded==runtimeHardwareConfig());
  handleHardwareConfigSave(&hw);step("hardware-noop");
  assert(nvsAttempts==1 && restConfigOperations.find(2)->status==Status::Saved);
  get.parameter.data=restConfigOperations.find(2)->id;handleConfigOperationRead(&get);
  assert(get.body.find("\"changed\":false")!=std::string::npos);
  assert(get.body.find("\"restartRequired\":true")!=std::string::npos);
  callback=true;handleHardwareConfigRead(&get);callback=false;
  assert(get.status==200 && get.body.find("supportedDisplays")!=std::string::npos);
  mutationHeld=true;callback=true;handleHardwareConfigRead(&get);callback=false;
  assert(get.status==503 && mutationHeld);mutationHeld=false;
  callback=true;handleHardwareConfigRead(&get);callback=false;
  assert(get.status==200 && !mutationHeld);
  for(int failure:{1,2,3}){
    reset();assert(writeRuntimeHardwarePersistent(original));
    nvsAttempts=0;writes.clear();const auto prior=nvsStored;
    nvsFailure=failure;handleHardwareConfigSave(&hw);step("hw-fail");
    assert(restConfigOperations.find(1)->status==Status::Failed);
    assert(nvsStored==prior && runtimeHardwareConfig()==original && nvsAttempts==1);
    get.parameter.data=restConfigOperations.find(1)->id;handleConfigOperationRead(&get);
    assert(get.body.find("restartRequired")==std::string::npos);
    nvsFailure=0;handleHardwareConfigSave(&hw);step("hw-retry");
    assert(nvsAttempts==2 && restConfigOperations.find(2)->status==Status::Saved);
    assert(runtimeHardwareConfig()!=original && nvsStored!=prior);
  }
  reset();for(int i=0;i<4;++i)send("bass=1");handleHardwareConfigSave(&hw);
  assert(hw.status==503 && nvsAttempts==0 && !restConfigOperations.find(1));
  reset();for(int i=0;i<4;++i)handleHardwareConfigSave(&hw);
  handleHardwareConfigSave(&hw);assert(hw.status==503 && nvsAttempts==0);
  reset();hw.has=false;handleHardwareConfigSave(&hw);assert(hw.status==400);hw.has=true;
  for(const char* invalid:{"GPIO42","-1","999999999999999999999999999999999","invalid"}){
    reset();hw.hardwareDisplay.data=invalid;handleHardwareConfigSave(&hw);
    assert(hw.status==400 && tone.entries.empty() && nvsAttempts==0);
  }
  reset();hw.hardwareDisplay.data="none";hw.hardwareAudio.data="max98357a";
  handleHardwareConfigSave(&hw);assert(hw.status==422 && tone.entries.empty());
  hw.hardwareAudio.data="none";
  reset();hw.allowed=false;handleHardwareConfigSave(&hw);assert(hw.status==403 && tone.entries.empty());hw.allowed=true;
  reset();sessionValid=false;handleHardwareConfigSave(&hw);assert(hw.status==401 && tone.entries.empty());
  for(int reason:{0,1,2}){
    reset();handleHardwareConfigSave(&hw);
    if(reason==0)sessionValid=false;else if(reason==1)++generation;else testNow+=30000;
    step("hw-cancel");assert(nvsAttempts==0 && restConfigOperations.find(1)->status==Status::Cancelled);
  }
  reset();handleHardwareConfigSave(&hw);get.parameter.data=restConfigOperations.find(1)->id;
  ++generation;handleConfigOperationRead(&get);assert(get.status==404);
  reset();{AsyncWebServerRequest gone;handleHardwareConfigSave(&gone);assert(gone.status==202);}
  step("hw-detached");assert(nvsAttempts==1);
  reset();handleHardwareConfigSave(&hw);
  restConfigOperations.find(1)->hardware.audio=static_cast<RuntimeAudioOutput>(255);
  step("hw-invalid-execution");assert(nvsAttempts==0 && restConfigOperations.find(1)->status==Status::Failed);
  reset();config.store.powerMode=MODE_HARD_POWER;send("bass=1");handleHardwareConfigSave(&hw);
  post.parameter.data="soft_standby";handlePowerSettingsSave(&post);
  hw.hardwareAudio.data="pcm5102a";handleHardwareConfigSave(&hw);
  step("tone");step("hardware-1");step("power");step("hardware-2");
  assert((writes==std::vector<std::string>{"tone","hardware-1","power","hardware-2"}));
  assert(runtimeHardwareConfig().audio==RuntimeAudioOutput::Pcm5102a);
  powerManager.asleep=true;
  assert(!cmd.exec("startupsource", "ha", 1, true));
  assert(!cmd.exec("source", "ha", 1, false));
  assert(!cmd.exec("ha_play", "http://ha.local/a.mp3", 1, false));
  assert(cmd.exec("wake", "", 1, false));
  assert(powerManager.asleep && powerManager.pendingWake);
  powerManager.serviceWake();
  assert(!powerManager.asleep);
  assert(cmd.exec("startupsource", "dlna", 1, true));
  assert(config.configuredStartup==SourceId::Dlna);
  cmd.exec("startupsource", "invalid", 1, true);
  assert(config.configuredStartup==SourceId::Dlna);
  std::cout<<"PASS production WS/REST handlers (HA/theme/power/hardware), FIFO, consumer and setters; fake RTOS/HTTP/NVS\n"
           <<"Result store bytes="<<sizeof(restConfigOperations)<<" queue item bytes="<<sizeof(QueuedToneCommand)<<"\n";
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--cxx", default=os.environ.get("CXX", "g++"))
    args = parser.parse_args()
    server = (ROOT / "src/core/netserver.cpp").read_text()
    config = (ROOT / "src/core/config.cpp").read_text()
    config_h = (ROOT / "src/core/config.h").read_text()
    handler = (ROOT / "src/core/commandhandler.cpp").read_text()
    source = PREFIX + "template<typename T>\n" + extract_function(config_h, "bool saveValue(T *field") + MIDDLE
    hardware_nvs = (ROOT / "src/hardware/runtime_hardware_config_nvs.cpp").read_text()
    source += hardware_nvs.replace('#include "runtime_hardware_config.h"', '').replace('#include <nvs.h>', '').replace(
        '#include "../core/m0_storage_diagnostics.h"',
        '#include "src/core/m0_storage_diagnostics.h"')
    for name in ("bool Config::setPowerMode", "bool Config::setHaName", "bool Config::setTftTheme", "bool Config::setTone", "bool Config::setBalance", "bool Config::setStartupMode", "bool Config::setStartupFixedVolume",
                 "bool Config::setLineOutEnabled", "bool Config::setLineOutVolume", "bool Config::setVuMeter"):
        source += extract_function(config, name) + "\n"
    for name in ("static bool parseVolumeValue", "static bool parseTimeInterval", "bool CommandHandler::exec"):
        source += extract_function(handler, name) + "\n"
    # Copy production layouts, then initialize fake queue/mutex handles.
    start = server.index("struct QueuedScrollSettingsCommand")
    end = server.index("voxone::netserver_backpressure::InsertResult reserveSnapshot", start)
    source += server[start:end].replace("configurationMutationMutex = nullptr", "configurationMutationMutex = &mutationHeld")
    for enum in ("ScrollCommandQueueStatus", "ToneCommandQueueStatus"):
        start = server.index("enum class " + enum)
        source += server[start:server.index("};", start)+2] + "\n"
    for name in ("static bool parseToneValue", "bool equalSecurityBinding", "ScrollCommandQueueStatus enqueueScrollSettingsCommand",
                 "WebSocketAuthorization queuedScrollCommandAuthorization", "ToneCommandQueueStatus enqueueToneCommand",
                 "WebSocketAuthorization queuedToneCommandAuthorization", "void sendScrollSettingsResult", "void sendConfigResult",
                 "void clearSensitive(char* value, size_t size) {",
                 "bool captureRestConfigOwner", "void enqueueRestConfig", "void handleConfigOperationRead(AsyncWebServerRequest* request) {", "bool executeRestConfig",
                 "void handleHaSettingsSave(AsyncWebServerRequest* request) {", "void handleDisplayThemeSave(AsyncWebServerRequest* request) {",
                 "void handlePowerSettingsSave(AsyncWebServerRequest* request) {", "void handlePowerSettingsRead(AsyncWebServerRequest* request) {",
                 "void handleHardwareConfigSave(AsyncWebServerRequest* request) {", "void handleHardwareConfigRead(AsyncWebServerRequest* request) {",
                 "void NetServer::serviceScrollSettings", "void NetServer::onWsMessage"):
        source += extract_function(server, name) + "\n"
    source += TESTS
    with tempfile.TemporaryDirectory(prefix="voxone-ws-config-") as work:
        cpp, binary = Path(work) / "harness.cpp", Path(work) / "harness"
        cpp.write_text(source)
        flags = ["-std=c++11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-DVOXONE_PROFILE_L0=1"]
        if args.sanitize:
            flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]
        subprocess.run([args.cxx, *flags, "-I", str(ROOT), str(cpp),
                        str(ROOT / "src/core/websocket_command.cpp"), str(ROOT / "src/core/display_scroll.cpp"),
                        str(ROOT / "src/hardware/runtime_hardware_config.cpp"),
                        str(ROOT / "src/hardware/runtime_hardware_web.cpp"),
                        str(ROOT / "src/displays/display_backend_selection.cpp"),
                        str(ROOT / "src/hardware/hardware_descriptor.cpp"),
                        "-o", str(binary)], check=True)
        subprocess.run([str(binary)], cwd=work, check=True)


if __name__ == "__main__":
    main()
