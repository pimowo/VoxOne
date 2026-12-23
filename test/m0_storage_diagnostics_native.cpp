#include "../src/core/m0_storage_diagnostics.h"
#include "../src/core/security_access_policy.h"
#include <cassert>
#include <string>
#include <thread>

int main() {
  using namespace voxone;
  using namespace storage_diag;
  assert(snapshot().attempts == 0);
  begin(); stage("writeWifi");
  assert(nvs("nvs_open", 0) == 0);
  assert(nvs("nvs_get_blob", 0x1102) == 0x1102);
  assert(nvs("nvs_commit", 0x1105) == 0x1105);
  phase(1); stage("eraseSecurity"); nvs("nvs_erase_key", 0x110d);
  core("rollback-failed", "wifi-write-failed");
  phase(2); stage("init-network"); finish("rollback-failed");
  auto s = snapshot();
  assert(s.transaction[0].code == 0x1105);
  assert(s.transaction[1].code == 0x110d);
  assert(std::string(s.transaction[0].errorStage) == "writeWifi");
  char a[kJsonCapacity], b[kJsonCapacity], small[8];
  assert(formatJson(s, a, sizeof(a)));
  assert(formatJson(snapshot(), b, sizeof(b)) && std::string(a) == b);
  assert(!formatJson(s, small, sizeof(small)));
  assert(std::string(a).find("ssid") == std::string::npos);
  assert(std::string(a).find("password") == std::string::npos);
  // Unrelated NVS activity after finish must not contaminate the attempt.
  nvs("other", -99); assert(snapshot().transaction[0].code == 0x1105);
  begin(); assert(snapshot().transaction[0].code == 0);
  std::thread unrelated([] { nvs("unrelated-task", 0x1105); });
  unrelated.join();
  assert(snapshot().transaction[0].code == 0);
  core("applied", "applied"); phase(2); stage("init-network");
  finish("rollback-failed");
  assert(std::string(snapshot().coreResult) == "applied");
  // Snapshot publication and readers run concurrently, including formatting.
  std::thread writer([] { for (unsigned i=0;i<10000;++i) {
    begin(); stage("writeWifi"); error("spiffs-write", -1); finish("wifi-write-failed");
  }});
  for (unsigned i=0;i<10000;++i) assert(formatJson(snapshot(), a, sizeof(a)));
  writer.join();

  assert(blockedReadAllowed(true, false, kRoute, sizeof(kRoute)-1));
  assert(!blockedReadAllowed(false, false, kRoute, sizeof(kRoute)-1));
  assert(!blockedReadAllowed(true, true, kRoute, sizeof(kRoute)-1));
  assert(!blockedReadAllowed(true, false, kRoute, sizeof(kRoute)));
  assert(!blockedReadAllowed(true, false, "/api/ready", 10));
  using namespace security;
  for (auto state : {SecurityState::Unconfigured, SecurityState::Open,
                    SecurityState::Protected, SecurityState::Locked}) {
    SecurityAccessRequest request{state, SecurityAccessMethod::Get, kRoute,
        false, true, false, false, true, true};
    assert(evaluateSecurityAccess(request) == SecurityAccessStatus::Allowed);
    request.hostValid = false;
    assert(evaluateSecurityAccess(request) == SecurityAccessStatus::InvalidHost);
    request.hostValid = true; request.originPresent = true;
    assert(evaluateSecurityAccess(request) == SecurityAccessStatus::InvalidOrigin);
    request.originValid = true;
    assert(evaluateSecurityAccess(request) == SecurityAccessStatus::Allowed);
    request.method = SecurityAccessMethod::Post;
    assert(evaluateSecurityAccess(request) == SecurityAccessStatus::MethodNotAllowed);
    request.method = SecurityAccessMethod::Get; request.path = "/api/diagnostics/storage/";
    assert(evaluateSecurityAccess(request) == SecurityAccessStatus::UnknownRoute);
  }
  SecurityAccessRequest protectedRoute{SecurityState::Protected, SecurityAccessMethod::Get,
      "/api/hardware", false, true, false, false, false, false};
  assert(evaluateSecurityAccess(protectedRoute) == SecurityAccessStatus::AuthenticationRequired);
}
