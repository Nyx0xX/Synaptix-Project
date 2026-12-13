#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace Core {

// Contiguous open-addressed hash map with 32-bit key, Fibonacci/avalanche mixing,
// and backward-shift deletion (no tombstones, single heap buffer, cache-friendly).
template <typename ValueT>
class FlatDwordMap {
public:
  explicit FlatDwordMap(size_t initialCapacity = 256) {
    Rehash(NextPow2(initialCapacity < 16 ? 16 : initialCapacity));
  }

  size_t Size() const { return m_count; }
  bool Empty() const { return m_count == 0; }
  size_t Capacity() const { return m_slots.size(); }

  void Clear() {
    for (auto &slot : m_slots) {
      slot.occupied = false;
      slot.key = 0;
      slot.value = ValueT{};
    }
    m_count = 0;
  }

  void Reserve(size_t expectedCount) {
    const size_t needed = (expectedCount * 10 + 6) / 7;
    if (needed > m_slots.size()) {
      Rehash(NextPow2(needed));
    }
  }

  ValueT *Find(uint32_t key) {
    if (m_slots.empty())
      return nullptr;
    const size_t mask = m_slots.size() - 1;
    size_t idx = HashKey(key) & mask;
    while (m_slots[idx].occupied) {
      if (m_slots[idx].key == key)
        return &m_slots[idx].value;
      idx = (idx + 1) & mask;
    }
    return nullptr;
  }

  const ValueT *Find(uint32_t key) const {
    if (m_slots.empty())
      return nullptr;
    const size_t mask = m_slots.size() - 1;
    size_t idx = HashKey(key) & mask;
    while (m_slots[idx].occupied) {
      if (m_slots[idx].key == key)
        return &m_slots[idx].value;
      idx = (idx + 1) & mask;
    }
    return nullptr;
  }

  bool TryGet(uint32_t key, ValueT &outValue) const {
    const ValueT *found = Find(key);
    if (!found)
      return false;
    outValue = *found;
    return true;
  }

  void InsertOrAssign(uint32_t key, const ValueT &value) {
    if ((m_count + 1) * 10 >= m_slots.size() * 7) {
      Rehash(m_slots.empty() ? 64 : m_slots.size() * 2);
    }
    const size_t mask = m_slots.size() - 1;
    size_t idx = HashKey(key) & mask;
    while (m_slots[idx].occupied) {
      if (m_slots[idx].key == key) {
        m_slots[idx].value = value;
        return;
      }
      idx = (idx + 1) & mask;
    }
    m_slots[idx].key = key;
    m_slots[idx].value = value;
    m_slots[idx].occupied = true;
    ++m_count;
  }

  bool Erase(uint32_t key) {
    if (m_slots.empty() || m_count == 0)
      return false;
    const size_t mask = m_slots.size() - 1;
    size_t idx = HashKey(key) & mask;
    while (m_slots[idx].occupied) {
      if (m_slots[idx].key == key) {
        EraseAt(idx);
        return true;
      }
      idx = (idx + 1) & mask;
    }
    return false;
  }

  template <typename Fn>
  void ForEach(Fn &&fn) const {
    for (const auto &slot : m_slots) {
      if (slot.occupied) {
        fn(slot.key, slot.value);
      }
    }
  }

  template <typename Pred>
  void EraseIf(Pred &&pred) {
    if (m_slots.empty() || m_count == 0)
      return;
    // Collect matching keys only if deletions occur, avoiding subtle cluster-wrap hazards.
    std::vector<uint32_t> doomed;
    for (const auto &slot : m_slots) {
      if (slot.occupied && pred(slot.key, slot.value)) {
        doomed.push_back(slot.key);
      }
    }
    for (uint32_t key : doomed) {
      Erase(key);
    }
  }

private:
  struct Slot {
    uint32_t key = 0;
    ValueT value{};
    bool occupied = false;
  };

  static size_t NextPow2(size_t v) {
    size_t p = 16;
    while (p < v)
      p <<= 1;
    return p;
  }

  static uint32_t HashKey(uint32_t k) {
    // Fibonacci + Murmur3 finalizer mix spreads 4-byte aligned pointers across buckets.
    uint32_t h = k * 2654435761u;
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    return h;
  }

  void EraseAt(size_t hole) {
    const size_t mask = m_slots.size() - 1;
    size_t cur = (hole + 1) & mask;
    while (m_slots[cur].occupied) {
      const size_t ideal = HashKey(m_slots[cur].key) & mask;
      const size_t distCur = (cur - ideal) & mask;
      const size_t distHole = (hole - ideal) & mask;
      if (distCur > distHole) {
        m_slots[hole] = std::move(m_slots[cur]);
        hole = cur;
      }
      cur = (cur + 1) & mask;
    }
    m_slots[hole] = Slot{};
    --m_count;
  }

  void Rehash(size_t newCap) {
    std::vector<Slot> oldSlots = std::move(m_slots);
    m_slots.assign(newCap, Slot{});
    m_count = 0;
    for (auto &slot : oldSlots) {
      if (slot.occupied) {
        InsertOrAssign(slot.key, slot.value);
      }
    }
  }

  std::vector<Slot> m_slots;
  size_t m_count = 0;
};

} // namespace Core
