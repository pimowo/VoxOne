#include "auth/account.h"

#include <utility>

namespace voxone::auth {

const char* accountStateId(AccountState s) {
  switch (s) {
    case AccountState::Absent:
      return "setup_required";
    case AccountState::Ready:
      return "ready";
    case AccountState::Corrupt:
      return "corrupt";
    case AccountState::StorageUnavailable:
      return "storage_unavailable";
  }
  return "unknown";
}

AccountStore::AccountStore(storage::FileSystem* fs, std::string dir, Pbkdf2 kdf, RandomFill rng, uint32_t iterations)
    : fs_(fs), dir_(std::move(dir)), kdf_(std::move(kdf)), rng_(std::move(rng)), iterations_(iterations) {}

AccountState AccountStore::load() {
  cred_ = Credential{};
  if (fs_ == nullptr) return state_ = AccountState::StorageUnavailable;
  fs_->remove(tempPath());  // leftover of an interrupted save; the credential file is the old one
  std::string data;
  switch (fs_->read(path(), data, kCredentialBytes)) {
    case storage::ReadResult::Missing:
      return state_ = AccountState::Absent;
    case storage::ReadResult::Ok:
      state_ = decodeCredential(data, cred_) ? AccountState::Ready : AccountState::Corrupt;
      secureWipe(data);
      return state_;
    default:
      return state_ = AccountState::Corrupt;
  }
}

bool AccountStore::derive(const std::string& password, Credential& c, bool newSalt) const {
  if (newSalt) {
    c = Credential{};
    c.iterations = iterations_;
    rng_(c.salt, kSaltBytes);
  }
  return kdf_(reinterpret_cast<const uint8_t*>(password.data()), password.size(), c.salt, kSaltBytes, c.iterations,
              c.key, kKeyBytes);
}

// temp file -> read back -> rename: an interruption leaves the previous file (or none).
bool AccountStore::save(const Credential& c) {
  if (fs_ == nullptr || !fs_->makeDir(dir_)) return false;
  std::string bytes = encodeCredential(c);
  std::string check;
  const bool ok = fs_->write(tempPath(), bytes) && fs_->read(tempPath(), check, kCredentialBytes) == storage::ReadResult::Ok &&
                  check == bytes && fs_->rename(tempPath(), path());
  secureWipe(bytes);
  secureWipe(check);
  if (!ok) fs_->remove(tempPath());
  return ok;
}

bool AccountStore::create(const std::string& password) {
  if (state_ != AccountState::Absent || checkPassword(password) != PasswordCheck::Ok) return false;
  Credential c;
  if (!derive(password, c, true) || !save(c)) {
    secureWipe(&c, sizeof(c));
    return false;
  }
  cred_ = c;
  secureWipe(&c, sizeof(c));
  state_ = AccountState::Ready;
  return true;
}

bool AccountStore::verify(const std::string& password) const {
  if (state_ != AccountState::Ready || password.size() > kPasswordMaxBytes) return false;
  Credential c = cred_;
  const bool ok = derive(password, c, false) && ctEqual(c.key, cred_.key, kKeyBytes);
  secureWipe(&c, sizeof(c));
  return ok;
}

bool AccountStore::change(const std::string& newPassword) {
  if (state_ != AccountState::Ready || checkPassword(newPassword) != PasswordCheck::Ok) return false;
  Credential c;
  if (!derive(newPassword, c, true) || !save(c)) {
    secureWipe(&c, sizeof(c));
    return false;
  }
  cred_ = c;
  secureWipe(&c, sizeof(c));
  return true;
}

bool AccountStore::remove() {
  if (fs_ == nullptr) return false;
  const bool ok = fs_->remove(tempPath()) && fs_->remove(path());
  if (ok) {
    secureWipe(&cred_, sizeof(cred_));
    cred_ = Credential{};
    state_ = AccountState::Absent;
  }
  return ok;
}

}  // namespace voxone::auth
