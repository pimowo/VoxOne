// The single local administrator (M2c): credential file in the GEN2 directory, created only
// through the local setup path, verified with PBKDF2, replaced atomically. No default password.
#pragma once

#include <cstdint>
#include <string>

#include "auth/credential.h"
#include "auth/crypto.h"
#include "storage/file_system.h"

namespace voxone::auth {

enum class AccountState : uint8_t {
  Absent,              // no credential: setup required
  Ready,               // credential valid
  Corrupt,             // file present but invalid: no login and no setup until a factory reset
  StorageUnavailable,  // no file system: no account possible
};
const char* accountStateId(AccountState s);

class AccountStore {
 public:
  // iterations: PBKDF2 iterations for new credentials (existing ones keep theirs).
  AccountStore(storage::FileSystem* fs, std::string dir, Pbkdf2 kdf, RandomFill rng, uint32_t iterations);

  AccountState load();
  AccountState state() const { return state_; }
  uint32_t storedIterations() const { return cred_.iterations; }

  // Absent -> Ready with a fresh random salt. False (state unchanged) if not Absent, the policy
  // rejects the password, the KDF fails or the atomic write fails.
  bool create(const std::string& password);
  // Ready only; derives with the stored salt/iterations and compares in constant time.
  bool verify(const std::string& password) const;
  // Ready only; new salt, atomic replace. The caller has verified the current password.
  bool change(const std::string& newPassword);
  // Removes the credential (and a leftover temp file): state Absent. False if removal failed.
  bool remove();

  std::string path() const { return dir_ + "/admin.cred"; }
  std::string tempPath() const { return dir_ + "/admin.cred.tmp"; }

 private:
  bool derive(const std::string& password, Credential& c, bool newSalt) const;
  bool save(const Credential& c);

  storage::FileSystem* fs_;
  std::string dir_;
  Pbkdf2 kdf_;
  RandomFill rng_;
  uint32_t iterations_;
  AccountState state_ = AccountState::Absent;
  Credential cred_;
};

}  // namespace voxone::auth
