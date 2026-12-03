// Per-IP brute-force lockout for the write API.
//
// Small, dependency-free and host-testable on purpose: this is the only brake
// on somebody guessing the API token from the LAN, so its eviction rule has to
// be provable by a unit test rather than by reading a lambda in WebSrv.cpp.
//
// Semantics
//   check(ip)          -> LOCKED after maxFails consecutive failures inside the
//                        window; ALLOW otherwise. Expired entries are forgotten.
//   recordFailure(ip)  -> false when the table is FULL and nothing has expired,
//                        i.e. the attempt cannot be accounted for. The caller
//                        must then refuse the request (fail closed) instead of
//                        silently dropping it, otherwise a handful of rotating
//                        source addresses would reset each other's counters and
//                        the lockout would never fire.
//   reset(ip)          -> a successful authentication forgets that IP.
//
// An entry is only evicted once its window has expired. Never evict a live
// counter: that is the defect this class exists to prevent.
//
// Dependencies: <stdint.h> and <string.h> only, so tests/host builds it natively.

#ifndef AUTH_LOCKOUT_H
#define AUTH_LOCKOUT_H

#include <stdint.h>
#include <string.h>

enum class LockoutVerdict { ALLOW, LOCKED };

class AuthLockout {
public:
  static const uint8_t kSize = 4;
  static const uint8_t kIpLen = 16; // dotted-quad IPv4 + NUL

  AuthLockout(uint16_t maxFails, uint32_t lockoutMs)
      : maxFails_(maxFails), lockoutMs_(lockoutMs) {}

  LockoutVerdict check(const char *ip, uint32_t nowMs) {
    if (ip == nullptr || ip[0] == '\0')
      return LockoutVerdict::ALLOW; // cannot key it; the token check still runs

    int slot = find(ip);
    if (slot >= 0 && expired(slot, nowMs))
      clear(slot), slot = -1;

    if (slot >= 0 && entries_[slot].consecutiveFails >= maxFails_)
      return LockoutVerdict::LOCKED;
    return LockoutVerdict::ALLOW;
  }

  // Returns false when a new failure cannot be recorded without discarding a
  // live counter. The caller must then refuse the request.
  bool recordFailure(const char *ip, uint32_t nowMs) {
    if (ip == nullptr || ip[0] == '\0')
      return true; // unkeyable request: nothing to account, token still gates

    int slot = find(ip);
    if (slot < 0) {
      slot = freeSlot();
      if (slot < 0)
        slot = expiredSlot(nowMs); // reuse only a dead entry
      if (slot < 0)
        return false; // table saturated with live counters: fail closed
      reset(slot);
      entries_[slot].inUse = true;
      copyIp(slot, ip);
    }

    if (entries_[slot].consecutiveFails < UINT16_MAX)
      ++entries_[slot].consecutiveFails;
    entries_[slot].lastFailureMs = nowMs;
    return true;
  }

  void reset(const char *ip) {
    if (ip == nullptr)
      return;
    const int slot = find(ip);
    if (slot >= 0)
      clear(slot);
  }

  // Exposed for tests only.
  uint16_t failures(const char *ip) const {
    const int slot = find(ip);
    return slot < 0 ? 0 : entries_[slot].consecutiveFails;
  }

  uint8_t liveEntries() const {
    uint8_t live = 0;
    for (uint8_t i = 0; i < kSize; ++i)
      if (entries_[i].inUse)
        ++live;
    return live;
  }

private:
  struct Entry {
    bool inUse = false;
    char ip[kIpLen] = {0};
    uint32_t lastFailureMs = 0;
    uint16_t consecutiveFails = 0;
  };

  // millis() wraps every ~49 days; compare signed deltas, never raw values.
  bool expired(int slot, uint32_t nowMs) const {
    return (int32_t)(nowMs - entries_[slot].lastFailureMs) >=
           (int32_t)lockoutMs_;
  }

  int find(const char *ip) const {
    for (uint8_t i = 0; i < kSize; ++i)
      if (entries_[i].inUse && strcmp(entries_[i].ip, ip) == 0)
        return i;
    return -1;
  }

  int freeSlot() const {
    for (uint8_t i = 0; i < kSize; ++i)
      if (!entries_[i].inUse)
        return i;
    return -1;
  }

  int expiredSlot(uint32_t nowMs) const {
    for (uint8_t i = 0; i < kSize; ++i)
      if (entries_[i].inUse && expired(i, nowMs))
        return i;
    return -1;
  }

  void clear(int slot) {
    entries_[slot] = Entry();
  }

  void reset(int slot) { clear(slot); }

  void copyIp(int slot, const char *ip) {
    strncpy(entries_[slot].ip, ip, kIpLen - 1);
    entries_[slot].ip[kIpLen - 1] = '\0';
  }

  Entry entries_[kSize];
  uint16_t maxFails_;
  uint32_t lockoutMs_;
};

#endif // AUTH_LOCKOUT_H
