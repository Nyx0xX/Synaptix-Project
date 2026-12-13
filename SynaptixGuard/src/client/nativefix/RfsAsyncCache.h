#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <emmintrin.h>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace NativeFix {
namespace RfsCache {

inline uint32_t Fnv1aLowerAscii(const char *src, char *outLower, size_t maxOut, size_t &outLen) {
  uint32_t hash = 2166136261u;
  size_t i = 0;
  if (src && maxOut > 0) {
    while (i + 1 < maxOut && src[i] != '\0') {
      unsigned char c = static_cast<unsigned char>(src[i]);
      if (c >= 'A' && c <= 'Z')
        c = static_cast<unsigned char>(c + ('a' - 'A'));
      if (outLower)
        outLower[i] = static_cast<char>(c);
      hash ^= c;
      hash *= 16777619u;
      ++i;
    }
    if (outLower)
      outLower[i] = '\0';
  }
  outLen = i;
  return hash;
}

inline uint32_t Fnv1aExactAscii(const char *src, size_t &outLen) {
  uint32_t hash = 2166136261u;
  size_t i = 0;
  if (src) {
    while (src[i] != '\0') {
      hash ^= static_cast<unsigned char>(src[i]);
      hash *= 16777619u;
      ++i;
    }
  }
  outLen = i;
  return hash;
}

// SSE2 128-byte XOR header unmask (8x 16-byte XORs replacing scalar 32-DWORD loops).
inline void Sse2Xor128Bytes(void *data128, const uint32_t *key32) {
  if (!data128 || !key32)
    return;
  auto *dst = reinterpret_cast<__m128i *>(data128);
  const auto *key = reinterpret_cast<const __m128i *>(key32);
  for (int i = 0; i < 8; ++i) {
    const __m128i v = _mm_loadu_si128(dst + i);
    const __m128i k = _mm_loadu_si128(key + i);
    _mm_storeu_si128(dst + i, _mm_xor_si128(v, k));
  }
}

// Bounded byte-budget LRU payload cache (default 32 MB) for hot RFS/archive blobs.
class LruByteCache {
public:
  explicit LruByteCache(size_t maxBytes = 32u * 1024u * 1024u) : m_maxBytes(maxBytes) {}

  bool Get(const std::string &key, std::vector<uint8_t> &outCopy) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_map.find(key);
    if (it == m_map.end())
      return false;
    m_lru.splice(m_lru.begin(), m_lru, it->second);
    outCopy = it->second->data;
    return true;
  }

  void Put(const std::string &key, const uint8_t *bytes, size_t size) {
    if (!bytes || size == 0 || size > m_maxBytes / 8u)
      return;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_map.find(key);
    if (it != m_map.end()) {
      m_currentBytes -= it->second->data.size();
      it->second->data.assign(bytes, bytes + size);
      m_currentBytes += size;
      m_lru.splice(m_lru.begin(), m_lru, it->second);
      EvictLocked();
      return;
    }
    m_lru.push_front(Entry{key, std::vector<uint8_t>(bytes, bytes + size)});
    m_map[key] = m_lru.begin();
    m_currentBytes += size;
    EvictLocked();
  }

  void Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_map.clear();
    m_lru.clear();
    m_currentBytes = 0;
  }

  size_t CurrentBytes() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_currentBytes;
  }

private:
  struct Entry {
    std::string key;
    std::vector<uint8_t> data;
  };

  void EvictLocked() {
    while (m_currentBytes > m_maxBytes && !m_lru.empty()) {
      const auto &back = m_lru.back();
      m_currentBytes -= back.data.size();
      m_map.erase(back.key);
      m_lru.pop_back();
    }
  }

  mutable std::mutex m_mutex;
  std::list<Entry> m_lru;
  std::unordered_map<std::string, std::list<Entry>::iterator> m_map;
  size_t m_maxBytes;
  size_t m_currentBytes = 0;
};

// Bounded open-Win32-HANDLE LRU pool (default 32 handles) replacing repeated fopen/fclose churn.
class LruHandlePool {
public:
  explicit LruHandlePool(size_t maxHandles = 32u) : m_maxHandles(maxHandles) {}

  ~LruHandlePool() { Clear(); }

  bool ReadAt(const char *filePath, uint64_t offset, void *dst, size_t size) {
    if (!filePath || !dst || size == 0)
      return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    HANDLE hFile = AcquireLocked(filePath);
    if (hFile == INVALID_HANDLE_VALUE)
      return false;

    LARGE_INTEGER li{};
    li.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(hFile, li, nullptr, FILE_BEGIN))
      return false;

    size_t totalRead = 0;
    auto *out = static_cast<uint8_t *>(dst);
    while (totalRead < size) {
      const DWORD chunk = static_cast<DWORD>((std::min)(size - totalRead, static_cast<size_t>(0x7FFFFFFF)));
      DWORD didRead = 0;
      if (!ReadFile(hFile, out + totalRead, chunk, &didRead, nullptr) || didRead == 0) {
        return false;
      }
      totalRead += didRead;
    }
    return true;
  }

  void Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto &entry : m_lru) {
      if (entry.handle != INVALID_HANDLE_VALUE) {
        CloseHandle(entry.handle);
      }
    }
    m_map.clear();
    m_lru.clear();
  }

  size_t OpenCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lru.size();
  }

private:
  struct HandleEntry {
    std::string path;
    HANDLE handle = INVALID_HANDLE_VALUE;
  };

  HANDLE AcquireLocked(const char *filePath) {
    const std::string key(filePath);
    auto it = m_map.find(key);
    if (it != m_map.end()) {
      m_lru.splice(m_lru.begin(), m_lru, it->second);
      return it->second->handle;
    }

    HANDLE hFile = CreateFileA(filePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
      return INVALID_HANDLE_VALUE;

    while (m_lru.size() >= m_maxHandles && !m_lru.empty()) {
      const auto &back = m_lru.back();
      if (back.handle != INVALID_HANDLE_VALUE) {
        CloseHandle(back.handle);
      }
      m_map.erase(back.path);
      m_lru.pop_back();
    }

    m_lru.push_front(HandleEntry{key, hFile});
    m_map[key] = m_lru.begin();
    return hFile;
  }

  mutable std::mutex m_mutex;
  std::list<HandleEntry> m_lru;
  std::unordered_map<std::string, std::list<HandleEntry>::iterator> m_map;
  size_t m_maxHandles;
};

struct RpkIndexedEntry {
  uint32_t rpkIdx = 0;
  int32_t dataOffset = 0;
  int32_t fileSize = 0;
};

// O(1) index built across RF's 161 loaded RPK directory trees (sub_8CF6D0 output).
class RpkDirectoryIndex {
public:
  void RebuildIfNeeded(const void *mgrPtr, uint32_t rpkCount, const uint8_t *rpkArrayBase) {
    if (!mgrPtr || !rpkArrayBase || rpkCount == 0 || rpkCount > 255)
      return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_mgr == mgrPtr && m_rpkCount == rpkCount && m_rpkBase == rpkArrayBase && !m_entries.empty())
      return;

    m_entries.clear();
    m_entries.reserve(28000);
    m_mgr = mgrPtr;
    m_rpkCount = rpkCount;
    m_rpkBase = rpkArrayBase;

    for (uint32_t idx = 0; idx < rpkCount; ++idx) {
      const uint8_t *rpk = rpkArrayBase + static_cast<size_t>(idx) * 276u;
      const uint8_t *dirBase = *reinterpret_cast<const uint8_t *const *>(rpk + 256u);
      const int32_t *offsets = *reinterpret_cast<const int32_t *const *>(rpk + 260u);
      const uint32_t *childTbl = *reinterpret_cast<const uint32_t *const *>(rpk + 264u);
      const uint32_t nodeCount = *reinterpret_cast<const uint32_t *>(rpk + 268u);
      if (!dirBase || !offsets || !childTbl || nodeCount == 0 || nodeCount > 200000u)
        continue;
      IndexNodeRecursive(idx, dirBase, offsets, childTbl, nodeCount, 0u, std::string{}, 0);
    }
  }

  bool Find(const char *relLowerPath, RpkIndexedEntry &out) const {
    if (!relLowerPath || !*relLowerPath)
      return false;
    while (*relLowerPath == '\\' || *relLowerPath == '/')
      ++relLowerPath;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_entries.find(relLowerPath);
    if (it == m_entries.end())
      return false;
    out = it->second;
    return true;
  }

  void Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_entries.clear();
    m_mgr = nullptr;
    m_rpkCount = 0;
    m_rpkBase = nullptr;
  }

private:
  void IndexNodeRecursive(uint32_t rpkIdx, const uint8_t *dirBase, const int32_t *offsets,
                          const uint32_t *childTbl, uint32_t nodeCount, uint32_t nodeIdx,
                          const std::string &prefix, int depth) {
    if (nodeIdx >= nodeCount || depth > 16)
      return;
    const uint8_t *node = dirBase + static_cast<size_t>(nodeIdx) * 64u;
    const uint16_t childCount = *reinterpret_cast<const uint16_t *>(node + 58u);
    const uint32_t childStart = *reinterpret_cast<const uint32_t *>(node + 60u);
    for (uint16_t c = 0; c < childCount; ++c) {
      const uint32_t childNode = childTbl[childStart + c];
      if (childNode >= nodeCount)
        continue;
      const uint8_t *cn = dirBase + static_cast<size_t>(childNode) * 64u;
      char rawName[56]{};
      std::memcpy(rawName, cn, 52);
      rawName[51] = '\0';
      char lowerName[56]{};
      size_t lowerLen = 0;
      Fnv1aLowerAscii(rawName, lowerName, sizeof(lowerName), lowerLen);

      std::string fullPath = prefix.empty() ? std::string(lowerName)
                                            : (prefix + "\\" + lowerName);
      if (offsets[childNode] != -1) {
        const int32_t size = *reinterpret_cast<const int32_t *>(cn + 52u);
        if (m_entries.find(fullPath) == m_entries.end()) {
          m_entries.emplace(std::move(fullPath), RpkIndexedEntry{rpkIdx, offsets[childNode], size});
        }
      } else {
        IndexNodeRecursive(rpkIdx, dirBase, offsets, childTbl, nodeCount, childNode, fullPath, depth + 1);
      }
    }
  }

  mutable std::mutex m_mutex;
  const void *m_mgr = nullptr;
  uint32_t m_rpkCount = 0;
  const uint8_t *m_rpkBase = nullptr;
  std::unordered_map<std::string, RpkIndexedEntry> m_entries;
};

} // namespace RfsCache
} // namespace NativeFix
