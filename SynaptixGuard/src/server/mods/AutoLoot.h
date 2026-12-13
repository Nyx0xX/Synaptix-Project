#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace Mods {
namespace AutoLoot {

constexpr int kMaxChannelMaps = 256;

struct AutoLootConfig {
  bool Enabled = false;
  bool RequireJade = true;
  bool NoParty = false;
  bool NeedFreeSlot = true;
  float MaxDistance = 300.0f;
  bool NoBoss = false;
  bool NoMAU = false;
  bool NoAnimus = false;
  bool NoSiegeMode = false;
  bool NoTowers = false;
  bool NoDead = true;
};

struct ConfigSnapshot {
  AutoLootConfig loot{};
  bool noDropEnabled = false;
  int mapCodeCount = 0;
  std::array<bool, kMaxChannelMaps> noDropMap{};

  bool IsNoDropMapIndex(int mapIdx) const {
    if (!noDropEnabled || mapIdx < 0 || mapIdx >= mapCodeCount ||
        mapIdx >= kMaxChannelMaps) {
      return false;
    }
    return noDropMap[static_cast<size_t>(mapIdx)];
  }
};

class SnapshotStore {
public:
  void Publish(const ConfigSnapshot &snap) {
    auto ptr = std::make_unique<ConfigSnapshot>(snap);
    const ConfigSnapshot *raw = ptr.get();
    {
      std::lock_guard<std::mutex> lock(writerMutex_);
      history_.push_back(std::move(ptr));
      active_.store(raw, std::memory_order_release);
      generation_.fetch_add(1, std::memory_order_release);
    }
  }

  const ConfigSnapshot *Current() const {
    return active_.load(std::memory_order_acquire);
  }

  uint64_t Generation() const {
    return generation_.load(std::memory_order_acquire);
  }

  void Reset() {
    std::lock_guard<std::mutex> lock(writerMutex_);
    active_.store(nullptr, std::memory_order_release);
    history_.clear();
    generation_.store(0, std::memory_order_release);
  }

private:
  mutable std::mutex writerMutex_;
  std::vector<std::unique_ptr<const ConfigSnapshot>> history_;
  std::atomic<const ConfigSnapshot *> active_{nullptr};
  std::atomic<uint64_t> generation_{0};
};

void Install();
void ReloadConfig();

} // namespace AutoLoot
} // namespace Mods
