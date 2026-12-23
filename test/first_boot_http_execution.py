#!/usr/bin/env python3
"""Execute the production provisioning handler with HTTP/storage adapters.
The separate transaction tests execute real persistence/rollback state machines.
"""
from pathlib import Path
import subprocess
import tempfile
import argparse
import os

root = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser()
p.add_argument('--cxx', default='g++')
a = p.parse_args()
source = (root / 'src/core/netserver.cpp').read_text()
start = source.index('void handleIndex(AsyncWebServerRequest * request) {')
end = source.index('  if (request->url() == "/" && !webBinding.normalPanel)', start)
handler = source[start:end] + '}\n'
prelude = r'''
#include <cassert>
#include <string>
#include <map>
#include "core/system_restart.h"
using String = std::string;
constexpr int HTTP_GET=0, HTTP_POST=1;
static bool busy=false, securityOk=true, credentialsValid=true, wifiSave=true;
static int commitResult=0, commits=0, schedules=0;
static uint32_t now=100;
static SystemRestartDeadline* timer;
struct Response { void addHeader(const char*,const char*){} };
using AsyncWebServerResponse = Response;
struct Param { String data; const String& value()const{return data;} };
struct AsyncWebServerRequest {
 int method()const{return HTTP_POST;} String url()const{return "/";}
 std::map<std::string,Param> params{{"ssid",{"test"}},{"pass",{"password"}},
 {"display",{"ssd1322"}},{"input",{"ec11"}},{"audio",{"pcm5102"}}};
 int code=0; std::string body;
 String arg(const char* key){return params[key].data;}
 bool hasArg(const char* key){return params.count(key);}
 bool hasParam(const char* key,bool){return params.count(key);}
 Param* getParam(const char* key,bool){return &params[key];}
 Response* beginResponse_P(int,const char*,const char*,int=0){static Response r;return &r;}
 void send(Response*){} void send(int c,const char*,const char* b){code=c;body=b;}
};
struct { bool blocksRequests(){return busy;} } systemOperationState;
bool securityRecoveryLoginRequired(){return false;}
void sendSecurityRecoveryLogin(AsyncWebServerRequest*){}
struct { int presentationSnapshot(){return 0;} } network;
namespace voxone {
namespace first_boot {
 enum class WebPage {FirstBootSetup,WifiRecovery};
 static WebPage page=WebPage::FirstBootSetup;
 struct Binding {bool wifiProvisioning; WebPage page;};
 Binding webBindingFor(int){return {true,page};}
}
namespace hardware {
 struct RuntimeHardwareConfig {};
 RuntimeHardwareConfig runtimeHardwareConfig(){return {};}
 int hardwareCapabilities(){return 0;}
 enum class RuntimeHardwareValidation {Valid,Invalid,Unsupported};
 RuntimeHardwareValidation makeRuntimeHardwareWebCandidate(RuntimeHardwareConfig,int,
 const char*,const char*,const char*,RuntimeHardwareConfig&){return RuntimeHardwareValidation::Valid;}
}
namespace configuration_mutation {
 enum class Owner {FirstBoot,WifiRecovery};
 int deviceCoordinator(){return 0;}
 struct Lease {Lease(int,Owner){} bool acquired(){return !busy;}};
}
namespace first_boot_transaction {
 enum class Result {Applied,WifiWriteFailed,SecurityUnavailable,RollbackFailed};
 Result commitDeviceFirstBootTransaction(hardware::RuntimeHardwareConfig,const char*,const char*,bool){
 ++commits;return static_cast<Result>(commitResult);}
 const char* resultName(Result){return "test";}
}
}
struct SecurityRuntimeLock {bool locked(){return securityOk;}};
struct {void print(const char*){} void println(const char*){}} Serial;
struct {bool saveWifiCredentials(const char*,const char*){return wifiSave;}} config;
bool apWifiCredentialsValid(const char*,const char*){return credentialsValid;}
const char* first_boot_setup_html=""; const char* emptyfs_html=""; int firstBootTemplateValue=0;
void scheduleSystemRestart(const char*){++schedules;timer->request(now);}
'''
# Arduino String has length(), and std::string provides the same operations here.
main = r'''
int main(){
 for(int result=0;result<4;++result){
  SystemRestartDeadline deadline;timer=&deadline;commitResult=result;
  AsyncWebServerRequest req;int before=schedules;handleIndex(&req);
  assert(req.code==(result==0?200:result==2?503:500));
  assert(schedules-before==(result==0?1:0));
  assert(!deadline.due(1599));assert(deadline.due(1600)==(result==0));
 }
 for(bool valid:{false,true}){
  SystemRestartDeadline deadline;timer=&deadline;credentialsValid=valid;securityOk=false;
  AsyncWebServerRequest req;int before=commits;handleIndex(&req);
  assert(req.code==(valid?503:400));assert(commits==before);assert(!deadline.due(2000));
 }
 securityOk=true;credentialsValid=true;
 voxone::first_boot::page=voxone::first_boot::WebPage::WifiRecovery;
 for(bool saved:{false,true}){
  SystemRestartDeadline deadline;timer=&deadline;wifiSave=saved;
  AsyncWebServerRequest req;handleIndex(&req);
  assert(req.code==(saved?200:500));assert(deadline.due(1600)==saved);
 }
}
'''
with tempfile.TemporaryDirectory(prefix='voxone-firstboot-http-') as temp:
    cpp = Path(temp)/'test.cpp'
    cpp.write_text(prelude+handler+main)
    exe = Path(temp)/'test'
    sanitizer = [] if os.name == 'nt' else [
        '-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    subprocess.run([a.cxx,'-std=c++11','-Wall','-Wextra','-Werror'] + sanitizer + [
        '-I'+str(root/'src'),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('FIRST BOOT production HTTP success/failure/recovery + deadline: PASS')
