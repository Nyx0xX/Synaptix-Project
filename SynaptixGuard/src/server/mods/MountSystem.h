#pragma once
#include "core/Core.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace MountSystem {

enum class TransferPhase : uint8_t {
  Idle = 0,
  PendingEquip = 1,
  PendingUnequip = 2,
  Completed = 3,
  Failed = 4,
};

struct PendingTransfer {
  TransferPhase phase = TransferPhase::Idle;
  uint32_t serial = 0;
  uint64_t session = 0;
  uint16_t clientIndex = 0;
  uint64_t targetRevision = 0;
  uint64_t startedMs = 0;
  uint64_t deadlineMs = 0;
  bool hadOldMount = false;
  std::array<char, 50> oldMount{};
  std::array<char, 50> newMount{};
};

struct TransferCompletion {
  uint32_t serial = 0;
  uint64_t session = 0;
  uint16_t clientIndex = 0;
  bool isEquip = false;
  bool ok = false;
  bool timedOut = false;
  bool hadOldMount = false;
  std::array<char, 50> oldMount{};
  std::array<char, 50> newMount{};
};

class AsyncTransferCoordinator {
public:
  static constexpr uint64_t kDefaultTimeoutMs = 10000;

  bool TryBegin(uint32_t serial, uint64_t session, uint16_t clientIndex,
                bool isEquip, uint64_t targetRevision, uint64_t nowMs,
                uint64_t timeoutMs, bool hadOldMount, const char *oldMount50,
                const char *newMount50) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pending_.find(serial) != pending_.end()) {
      return false;
    }
    PendingTransfer pt{};
    pt.phase = isEquip ? TransferPhase::PendingEquip
                       : TransferPhase::PendingUnequip;
    pt.serial = serial;
    pt.session = session;
    pt.clientIndex = clientIndex;
    pt.targetRevision = targetRevision;
    pt.startedMs = nowMs;
    pt.deadlineMs = nowMs + timeoutMs;
    pt.hadOldMount = hadOldMount;
    if (oldMount50) {
      std::memcpy(pt.oldMount.data(), oldMount50, 50);
    }
    if (newMount50) {
      std::memcpy(pt.newMount.data(), newMount50, 50);
    }
    pending_.emplace(serial, pt);
    return true;
  }

  bool HasPending(uint32_t serial) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_.find(serial) != pending_.end();
  }

  bool NotifyOutcome(uint32_t serial, uint64_t session,
                     uint64_t completedRevision, bool ok) {
    TransferCompletion comp{};
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = pending_.find(serial);
      if (it == pending_.end() || it->second.session != session) {
        return false;
      }
      if (ok && completedRevision < it->second.targetRevision) {
        return false;
      }
      const PendingTransfer &pt = it->second;
      comp.serial = pt.serial;
      comp.session = pt.session;
      comp.clientIndex = pt.clientIndex;
      comp.isEquip = (pt.phase == TransferPhase::PendingEquip);
      comp.ok = ok;
      comp.timedOut = false;
      comp.hadOldMount = pt.hadOldMount;
      comp.oldMount = pt.oldMount;
      comp.newMount = pt.newMount;
      pending_.erase(it);
    }
    return completions_.TryPush(std::move(comp));
  }

  void Cancel(uint32_t serial) {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.erase(serial);
  }

  template <typename Container>
  size_t Poll(uint64_t nowMs, Container &out) {
    size_t count = completions_.Drain(out);
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = pending_.begin(); it != pending_.end();) {
      if (nowMs >= it->second.deadlineMs) {
        TransferCompletion comp{};
        comp.serial = it->second.serial;
        comp.session = it->second.session;
        comp.clientIndex = it->second.clientIndex;
        comp.isEquip = (it->second.phase == TransferPhase::PendingEquip);
        comp.ok = false;
        comp.timedOut = true;
        comp.hadOldMount = it->second.hadOldMount;
        comp.oldMount = it->second.oldMount;
        comp.newMount = it->second.newMount;
        out.push_back(std::move(comp));
        it = pending_.erase(it);
        ++count;
      } else {
        ++it;
      }
    }
    return count;
  }

  uint64_t QueueOverflowCount() const { return completions_.OverflowCount(); }

  void Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.clear();
    completions_.Clear();
  }

private:
  mutable std::mutex mutex_;
  std::unordered_map<uint32_t, PendingTransfer> pending_;
  Synaptix::BoundedMpscQueue<TransferCompletion, 1024> completions_;
};

using TransferCompletionFn = void (*)(const TransferCompletion &);

bool InstallPersistence();
void UninstallPersistence();
bool CanTransfer(uint32_t serial);
bool NeedsSave(uint32_t serial);
bool HasPendingTransfer(uint32_t serial);
bool BeginAsyncTransfer(uint32_t serial, uint16_t clientIndex, bool isEquip,
                        bool hadOldMount, const char *oldMount50,
                        const char *newMount50);
void CancelAsyncTransfer(uint32_t serial);
void RegisterTransferCallback(TransferCompletionFn cb);
void OnMainLoopTick();
void RejectSave(uint32_t serial);
bool GetLoadedItem(uint32_t serial, char (&item)[50], bool &equipped);
void SetEquippedItem(uint32_t serial, const char *item);
} // namespace MountSystem
