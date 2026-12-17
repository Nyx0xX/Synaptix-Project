// ============================================================================
// SYNAPTIX CLIENT UI: NATIVE 4.15 ICON PROVIDER IMPLEMENTATION
// ============================================================================
// Verified RF_Online_415.bin pointer chains (ImageBase = 0x00400000, no ASLR):
//
// 1. CSpriteMgr -> CSprite -> SPR_FRAME -> IDirect3DTexture9*:
//    - s_pSpriteMgr: VA 0x027BE9F8 (RVA 0x023BE9F8, sub_5F6A70 C:400271, sub_747A70 C:547887)
//    - g_pSpriteMgr: VA 0x027BBA20 (RVA 0x023BBA20, sub_762F70 C:561662, alias fallback)
//    - CSpriteMgr (0xC0 B): CSpriteEntry* m_pSlots[48] at +0x00 (sub_7471E0 C:547546)
//    - CSpriteEntry (0x1C B): CSprite* m_pSprite at +0x04 (sub_747270 C:547555)
//    - CSprite (0x104 B, sub_8B80F0 C:733202, sub_8B8620 C:733486):
//        +0x00 uint32_t   m_bLoaded
//        +0x04 uint32_t   m_dwActionNum (< 16)
//        +0x14 uint16_t   m_wFrameCount[16] (action 0 count = page count, sub_7477D0 C:547765)
//        +0x44 SPR_FRAME* m_pFrames[16]     (action 0 array of 20-byte SPR_FRAMEs)
//    - SPR_FRAME (0x14 = 20 B, sub_8B80F0 C:733259-733280, sub_8DB380 C:758648-758695):
//        +0x08 uint16_t           xs (visible width, sub_8B9580 C:734345)
//        +0x0A uint16_t           ys (visible height, sub_8B95E0 C:734371)
//        +0x0C uint16_t           xl (PoT texture width, sub_8B8620 C:733596)
//        +0x0E uint16_t           yl (PoT texture height, sub_8B8620 C:733602)
//        +0x10 IDirect3DTexture9* pTexture (D3DXCreateTexture D3DPOOL_MANAGED,
//                                           LockRect vtbl+76, UnlockRect vtbl+80,
//                                           SetTexture vtbl+260 in sub_8B4AA0 C:731294)
//
// 2. Item.edf Record -> (modelId, iconId) -> item.spr sheet & tile:
//    - g_pItemDataMgr: VA 0x027BB9D4 (RVA 0x023BB9D4, sub_5BEB90 C:371762)
//    - sub_5DC080 (C:386840) -> sub_5CD8C0 (C:379604): 46 tables of 12 B RecordArray
//        { uint32_t count; uint32_t stride; uintptr_t dataPtr; } at mgr + 12 * clientKind
//    - CItemRecord: +72 (0x48) uint32_t m_dwModel (sub_4154E0 C:143087),
//                   +76 (0x4C) uint32_t m_dwIconID (sub_468910 C:188160)
//    - MountSystem detour (MountSystem.cpp:437-444): IsMountDescriptor(model) -> sheet 38
//    - 4.55 ItemFormat455Bridge virtual mounts (cloakIdx >= nativeCloakCount or table 46)
//    - sub_747400 (C:547595-547762): exact sheet switch + sheet 12 > 1023 -> sheet 37
//
// 3. SkillForce.edf Record -> iconId -> item.spr sheet & tile:
//    - g_pGameData: VA 0x027BB9D0 (RVA 0x023BB9D0, sub_5BEA50 C:371724)
//    - sub_5D7540 (C:384943) / sub_465AB0 (C:186499) / sub_5D7FE0 (C:385288-385297):
//        effectCode 0 (Skill)      -> Block 1 at mgr + 60 (+0x3C, sub_5D76E0) -> iconType 1 -> sheet 1
//        effectCode 1 (Force)      -> Block 0 at mgr + 48 (+0x30, sub_5D7640) -> iconType 3 -> sheet 2
//        effectCode 2 (ClassSkill) -> Block 2 at mgr + 72 (+0x48, sub_5D7780) -> iconType 2 -> sheet 26
//        effectCode 3 (Bullet)     -> Block 3 at mgr + 84 (+0x54, sub_5D7820) -> iconType 2 -> sheet 26
//    - CSkillForceRecord: +8 (0x08) uint32_t dwIconIdx (sub_415AB0 C:143326, sub_56C100 C:335218)

#include "core/Globals.h"
#include "ui/NativeIconProvider.h"
#include "core/SafeRead.h"

#ifdef SYNAPTIXCLIENT_EXPORTS
#include "mods/ItemFormat455Bridge.h"
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace UI {
namespace NativeIconProvider {

namespace {

// ============================================================================
// VERIFIED RF_Online_415.bin ADDRESSES & OFFSETS
// ============================================================================
constexpr uintptr_t kAddrGameState      = 0x00FEF950u; // int g_nGameState (20 = InGame)
constexpr uintptr_t kAddrSpriteMgrMain  = 0x027BE9F8u; // s_pSpriteMgr (sub_5F6A70)
constexpr uintptr_t kAddrSpriteMgrAlias = 0x027BBA20u; // g_pSpriteMgr (sub_762F70 alias)
constexpr uintptr_t kAddrGameDataPtr    = 0x027BB9D0u; // CGameData* (SkillForce.edf tables)
constexpr uintptr_t kAddrItemDataMgrPtr = 0x027BB9D4u; // CItemDataMgr* (Item.edf tables)

constexpr uint8_t   kMaxSpriteSlots     = 48u;         // 0x30 (sub_7471E0)
constexpr uint8_t   kMaxItemTables      = 46u;         // 0x2E (sub_5DC080)
constexpr size_t    kOffSpriteEntryPtr  = 0x04u;       // CSpriteEntry::m_pSprite
constexpr size_t    kOffSpriteLoaded    = 0x00u;       // CSprite::m_bLoaded
constexpr size_t    kOffSpriteActNum    = 0x04u;       // CSprite::m_dwActionNum
constexpr size_t    kOffSpriteFrmCounts = 0x14u;       // CSprite::m_wFrameCount[16]
constexpr size_t    kOffSpriteFrames    = 0x44u;       // CSprite::m_pFrames[16]
constexpr size_t    kSizeSpriteStruct   = 0x84u;       // Safe readable span through m_pFrames[15]
constexpr size_t    kSizeSprFrame       = 0x14u;       // sizeof(SPR_FRAME) == 20 bytes
constexpr size_t    kOffSprFrameXs      = 0x08u;       // uint16_t visible width
constexpr size_t    kOffSprFrameYs      = 0x0Au;       // uint16_t visible height
constexpr size_t    kOffSprFrameXl      = 0x0Cu;       // uint16_t PoT texture width
constexpr size_t    kOffSprFrameYl      = 0x0Eu;       // uint16_t PoT texture height
constexpr size_t    kOffSprFrameTex     = 0x10u;       // IDirect3DTexture9*

constexpr size_t    kOffItemRecModel    = 72u;         // CItemRecord::m_dwModel (sub_4154E0)
constexpr size_t    kOffItemRecIcon     = 76u;         // CItemRecord::m_dwIconID (sub_468910)
constexpr size_t    kMinItemRecStride   = 80u;         // Minimum bytes covering model + icon
constexpr size_t    kOffSfRecIcon       = 8u;          // CSkillForceRecord::dwIconIdx (sub_415AB0)
constexpr size_t    kMinSfRecStride     = 12u;

constexpr size_t    kOffSfTableForce      = 48u;       // dword_27BB9D0 + 12*4 (Block 0, sub_5D7640)
constexpr size_t    kOffSfTableSkill      = 60u;       // dword_27BB9D0 + 15*4 (Block 1, sub_5D76E0)
constexpr size_t    kOffSfTableClassSkill = 72u;       // dword_27BB9D0 + 18*4 (Block 2, sub_5D7780)
constexpr size_t    kOffSfTableBullet     = 84u;       // dword_27BB9D0 + 21*4 (Block 3, sub_5D7820)

constexpr int       kGameStateInGame    = 20;
constexpr size_t    kMaxItemCacheEntries = 8192u;
constexpr size_t    kMaxSfCacheEntries   = 2048u;

// Verified bijection from RF_Online_415.bin byte_AA4560[0..36]:
//   ZoneServer tableCode (0..36) -> client Item.edf kind (CRecord + 88).
constexpr uint8_t kServerTableToClientKind[37] = {
    0x01, // 0  Upper
    0x02, // 1  Lower
    0x03, // 2  Gauntlet
    0x04, // 3  Shoe
    0x05, // 4  Helmet
    0x07, // 5  Shield
    0x06, // 6  Weapon
    0x08, // 7  Cloak
    0x09, // 8  Ring
    0x0A, // 9  Amulet
    0x0B, // 10 Bullet
    0x0C, // 11 MakeTool
    0x0E, // 12 Bag
    0x0D, // 13 Potion
    0x00, // 14 Face
    0x12, // 15 Force
    0x0F, // 16 Battery
    0x10, // 17 Ore
    0x11, // 18 Resource
    0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B,
    0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24
};

// Inverse table: client Item.edf kind (0..36) -> ZoneServer tableCode (0..36).
constexpr uint8_t kClientKindToServerTable[37] = {
    14, 0,  1,  2,  3,  4,  6,  5,  7,  8,  9,  10, 11, 13, 12,
    16, 17, 18, 15, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29,
    30, 31, 32, 33, 34, 35, 36
};

// Zero-init ImTextureRef padding bytes so ImGui's memcmp-based
// ImDrawCmd_HeaderCompare merges consecutive draws from the same sheet texture.
inline ImTextureRef MakeTextureRef(ImTextureID texId) {
    ImTextureRef ref{};
    std::memset(&ref, 0, sizeof(ref));
    ref._TexID = texId;
    return ref;
}

// ============================================================================
// CACHE STATE (Protected by g_cacheMutex)
// ============================================================================
struct ProviderCache {
    std::unordered_map<uint32_t, ResolvedIcon> itemIcons;
    std::unordered_map<uint32_t, ResolvedIcon> sfIcons;
    uintptr_t cachedItemSprPtr = 0;
    int       lastGameState    = 0;
};

std::mutex        g_cacheMutex;
ProviderCache     g_cache{};
std::atomic<bool> g_deviceLost{false};

void ClearCacheLocked() {
    g_cache.itemIcons.clear();
    g_cache.sfIcons.clear();
    g_cache.cachedItemSprPtr = 0;
}

#ifdef SYNAPTIXCLIENT_EXPORTS
// ============================================================================
// SEH-ISOLATED POD HELPERS (ZERO C++ objects with unwind inside __try)
// ============================================================================

struct RawSprFramePod {
    uintptr_t texturePtr;
    uint16_t  xs;
    uint16_t  ys;
    uint16_t  xl;
    uint16_t  yl;
};

struct RawItemIconPod {
    uint32_t modelId;
    uint32_t iconId;
};

int ReadNativeGameStateSafe() {
    __try {
        const auto* pState = reinterpret_cast<const int*>(kAddrGameState);
        if (SafeRead::IsBad(pState, sizeof(int))) return 0;
        return *pState;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool IsLiveD3D9TextureSafe(uintptr_t texAddr) {
    if (!texAddr) return false;
    __try {
        const auto* pTex = reinterpret_cast<void* const*>(texAddr);
        if (SafeRead::IsBad(pTex, sizeof(void*))) return false;
        const void* pVtbl = *pTex;
        // IDirect3DTexture9 has 22 vtable slots (0..21); verify vtable memory is mapped.
        if (!pVtbl || SafeRead::IsBad(pVtbl, 22u * sizeof(void*))) return false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uintptr_t ReadSpritePtrSafe(uint8_t spriteSlot) {
    if (spriteSlot >= kMaxSpriteSlots) return 0;
    __try {
        uintptr_t mgrAddr = 0;
        const auto* pMain = reinterpret_cast<const uintptr_t*>(kAddrSpriteMgrMain);
        if (!SafeRead::IsBad(pMain, sizeof(uintptr_t))) {
            mgrAddr = *pMain;
        }
        if (!mgrAddr) {
            const auto* pAlias = reinterpret_cast<const uintptr_t*>(kAddrSpriteMgrAlias);
            if (!SafeRead::IsBad(pAlias, sizeof(uintptr_t))) {
                mgrAddr = *pAlias;
            }
        }
        if (!mgrAddr) return 0;

        const auto* pSlots = reinterpret_cast<const uintptr_t*>(mgrAddr);
        if (SafeRead::IsBad(pSlots + spriteSlot, sizeof(uintptr_t))) return 0;

        const uintptr_t entryAddr = pSlots[spriteSlot];
        if (!entryAddr) return 0;
        if (SafeRead::IsBad(reinterpret_cast<const void*>(entryAddr), kOffSpriteEntryPtr + sizeof(uintptr_t))) {
            return 0;
        }

        const uintptr_t sprAddr = *reinterpret_cast<const uintptr_t*>(entryAddr + kOffSpriteEntryPtr);
        if (!sprAddr) return 0;
        if (SafeRead::IsBad(reinterpret_cast<const void*>(sprAddr), kSizeSpriteStruct)) {
            return 0;
        }

        const uint32_t loaded = *reinterpret_cast<const uint32_t*>(sprAddr + kOffSpriteLoaded);
        if (loaded == 0u) return 0;

        return sprAddr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool ReadSpriteFrameSafe(uintptr_t sprAddr, uint8_t actionIdx, uint8_t frameIdx, RawSprFramePod& out) {
    out = RawSprFramePod{};
    if (!sprAddr || actionIdx >= 16u) return false;
    __try {
        if (SafeRead::IsBad(reinterpret_cast<const void*>(sprAddr), kSizeSpriteStruct)) {
            return false;
        }
        const uint32_t loaded = *reinterpret_cast<const uint32_t*>(sprAddr + kOffSpriteLoaded);
        const uint32_t actNum = *reinterpret_cast<const uint32_t*>(sprAddr + kOffSpriteActNum);
        if (loaded == 0u || actNum == 0u || actNum > 16u || actionIdx >= actNum) {
            return false;
        }

        const auto* frameCounts = reinterpret_cast<const uint16_t*>(sprAddr + kOffSpriteFrmCounts);
        const uint16_t frameCount = frameCounts[actionIdx];
        if (frameIdx >= frameCount) return false;

        const auto* frameArrays = reinterpret_cast<const uintptr_t*>(sprAddr + kOffSpriteFrames);
        const uintptr_t arrayBase = frameArrays[actionIdx];
        if (!arrayBase) return false;

        const uintptr_t frameAddr = arrayBase + static_cast<uintptr_t>(frameIdx) * kSizeSprFrame;
        if (SafeRead::IsBad(reinterpret_cast<const void*>(frameAddr), kSizeSprFrame)) {
            return false;
        }

        const auto* fBytes = reinterpret_cast<const uint8_t*>(frameAddr);
        const uintptr_t texAddr = *reinterpret_cast<const uintptr_t*>(fBytes + kOffSprFrameTex);
        if (!IsLiveD3D9TextureSafe(texAddr)) return false;

        out.texturePtr = texAddr;
        out.xs         = *reinterpret_cast<const uint16_t*>(fBytes + kOffSprFrameXs);
        out.ys         = *reinterpret_cast<const uint16_t*>(fBytes + kOffSprFrameYs);
        out.xl         = *reinterpret_cast<const uint16_t*>(fBytes + kOffSprFrameXl);
        out.yl         = *reinterpret_cast<const uint16_t*>(fBytes + kOffSprFrameYl);
        return out.xs > 0u && out.ys > 0u && out.xl > 0u && out.yl > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Reads a native Item.edf record directly from CItemDataMgr (dword_27BB9D4)
// without executing game code (mirrors sub_5DC080 -> sub_5CD8C0).
bool ReadNativeItemRecordSafe(uint8_t clientKind, uint16_t itemIndex, RawItemIconPod& out) {
    out = RawItemIconPod{};
    if (clientKind >= kMaxItemTables) return false;
    __try {
        const auto* ppMgr = reinterpret_cast<const uintptr_t*>(kAddrItemDataMgrPtr);
        if (SafeRead::IsBad(ppMgr, sizeof(uintptr_t))) return false;
        const uintptr_t mgrAddr = *ppMgr;
        if (!mgrAddr) return false;

        const uintptr_t tblAddr = mgrAddr + static_cast<uintptr_t>(clientKind) * 12u;
        if (SafeRead::IsBad(reinterpret_cast<const void*>(tblAddr), 12u)) return false;

        const auto* hdr = reinterpret_cast<const uint32_t*>(tblAddr);
        const uint32_t count   = hdr[0];
        const uint32_t stride  = hdr[1];
        const uintptr_t base   = static_cast<uintptr_t>(hdr[2]);
        if (itemIndex >= count || stride < kMinItemRecStride || !base) return false;

        const uintptr_t recAddr = base + static_cast<uintptr_t>(itemIndex) * static_cast<uintptr_t>(stride);
        if (SafeRead::IsBad(reinterpret_cast<const void*>(recAddr), kMinItemRecStride)) return false;

        out.modelId = *reinterpret_cast<const uint32_t*>(recAddr + kOffItemRecModel);
        out.iconId  = *reinterpret_cast<const uint32_t*>(recAddr + kOffItemRecIcon);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Reads a native SkillForce.edf record icon index directly from CGameData (dword_27BB9D0)
// without executing game code (mirrors sub_5D7540 -> sub_5CD8C0).
bool ReadNativeSkillForceIconIdSafe(uint8_t effectCode, uint16_t effectIndex, uint32_t& outIconId) {
    outIconId = 0;
    size_t tableOffset = 0;
    switch (effectCode) {
        case 0u: tableOffset = kOffSfTableSkill;      break; // Skill.dat -> Block 1 (+0x3C)
        case 1u: tableOffset = kOffSfTableForce;      break; // Force.dat -> Block 0 (+0x30)
        case 2u: tableOffset = kOffSfTableClassSkill; break; // ClassSkill.dat -> Block 2 (+0x48)
        case 3u: tableOffset = kOffSfTableBullet;     break; // BulletEffect -> Block 3 (+0x54)
        default: return false;
    }

    __try {
        const auto* ppData = reinterpret_cast<const uintptr_t*>(kAddrGameDataPtr);
        if (SafeRead::IsBad(ppData, sizeof(uintptr_t))) return false;
        const uintptr_t dataAddr = *ppData;
        if (!dataAddr) return false;

        const uintptr_t tblAddr = dataAddr + tableOffset;
        if (SafeRead::IsBad(reinterpret_cast<const void*>(tblAddr), 12u)) return false;

        const auto* hdr = reinterpret_cast<const uint32_t*>(tblAddr);
        const uint32_t count  = hdr[0];
        const uint32_t stride = hdr[1];
        const uintptr_t base  = static_cast<uintptr_t>(hdr[2]);
        if (effectIndex >= count || stride < kMinSfRecStride || !base) return false;

        const uintptr_t recAddr = base + static_cast<uintptr_t>(effectIndex) * static_cast<uintptr_t>(stride);
        if (SafeRead::IsBad(reinterpret_cast<const void*>(recAddr), kMinSfRecStride)) return false;

        outIconId = *reinterpret_cast<const uint32_t*>(recAddr + kOffSfRecIcon);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryResolve455MountRecord(uint8_t clientKind, uint16_t itemIndex, RawItemIconPod& out) {
    out = RawItemIconPod{};
    if (!Mods::ItemFormat455Bridge::Has455Mounts()) return false;

    if (clientKind == Synaptix::Mount455::kClientCloakTableId) {
        Mods::Item455Codec::MountItemEntry entry{};
        if (Mods::ItemFormat455Bridge::TryGetMountByAssignedCloakIndex(itemIndex, entry)) {
            out.modelId = entry.modelDescriptor;
            out.iconId  = entry.iconId;
            return true;
        }
        return false;
    }

    if (clientKind == Synaptix::Mount455::kClientMountTableId) {
        const auto mounts = Mods::ItemFormat455Bridge::CopyAllMounts();
        if (itemIndex < mounts.size()) {
            out.modelId = mounts[itemIndex].modelDescriptor;
            out.iconId  = mounts[itemIndex].iconId;
            return true;
        }
    }
    return false;
}

// Verifies live InGame state + item.spr reload generation under g_cacheMutex.
// Returns the live item.spr CSprite* address when ready, or 0 if unavailable.
uintptr_t ValidateLiveSpriteSessionLocked() {
    if (g_deviceLost.load(std::memory_order_acquire)) {
        return 0;
    }

    const int state = ReadNativeGameStateSafe();
    if (state != kGameStateInGame) {
        if (g_cache.lastGameState == kGameStateInGame ||
            !g_cache.itemIcons.empty() || !g_cache.sfIcons.empty() ||
            g_cache.cachedItemSprPtr != 0) {
            ClearCacheLocked();
        }
        g_cache.lastGameState = state;
        return 0;
    }
    g_cache.lastGameState = state;

    const uintptr_t curItemSpr = ReadSpritePtrSafe(kSpriteSlotItem);
    if (!curItemSpr) {
        if (g_cache.cachedItemSprPtr != 0) {
            ClearCacheLocked();
        }
        return 0;
    }

    if (g_cache.cachedItemSprPtr != curItemSpr) {
        ClearCacheLocked();
        g_cache.cachedItemSprPtr = curItemSpr;
    }
    return curItemSpr;
}

ResolvedIcon ResolveSpriteTileInternal(uintptr_t sprAddr,
                                       uint8_t sheetIndex,
                                       uint32_t localIcon,
                                       uint16_t tileSize) {
    ResolvedIcon out{};
    if (!sprAddr || tileSize == 0u) return out;

    RawSprFramePod frame{};
    if (!ReadSpriteFrameSafe(sprAddr, 0u, sheetIndex, frame)) {
        return out;
    }

    const SpriteSheetDims dims{ frame.xs, frame.ys, frame.xl, frame.yl };
    const TileUV uv = ComputeSpriteTileUVFromDims(localIcon, dims, tileSize);
    if (!uv.valid) return out;

    out.texture = static_cast<ImTextureID>(frame.texturePtr);
    out.uv0     = uv.uv0;
    out.uv1     = uv.uv1;
    out.valid   = (out.texture != 0);
    return out;
}

#endif // SYNAPTIXCLIENT_EXPORTS

} // namespace

// ============================================================================
// PURE TESTABLE MATH & TABLE MAPPING HELPERS
// ============================================================================

TileUV ComputeSpriteTileUV(int tileIndex, int cols, int rows,
                           float tileW, float tileH,
                           float texW, float texH) {
    TileUV out{};
    if (tileIndex < 0 || cols <= 0 || rows <= 0) return out;
    if (!std::isfinite(tileW) || !std::isfinite(tileH) ||
        !std::isfinite(texW)  || !std::isfinite(texH)) {
        return out;
    }
    if (tileW <= 0.0f || tileH <= 0.0f || texW <= 0.0f || texH <= 0.0f) {
        return out;
    }

    const int col = tileIndex % cols;
    const int row = tileIndex / cols;
    if (row < 0 || row >= rows) return out;

    const float uStep = tileW / texW;
    const float vStep = tileH / texH;
    const float u0 = static_cast<float>(col) * uStep;
    const float v0 = static_cast<float>(row) * vStep;
    const float u1 = u0 + uStep;
    const float v1 = v0 + vStep;

    if (u0 < 0.0f || v0 < 0.0f || u1 > 1.0001f || v1 > 1.0001f) {
        return out;
    }

    out.uv0   = ImVec2(u0, v0);
    out.uv1   = ImVec2((std::min)(u1, 1.0f), (std::min)(v1, 1.0f));
    out.valid = (out.uv1.x > out.uv0.x && out.uv1.y > out.uv0.y);
    return out;
}

TileUV ComputeSpriteTileUVFromDims(uint32_t localIcon,
                                   const SpriteSheetDims& dims,
                                   uint16_t tileSize) {
    TileUV out{};
    if (tileSize == 0u || dims.visibleW == 0u || dims.visibleH == 0u ||
        dims.texW == 0u || dims.texH == 0u) {
        return out;
    }
    if (localIcon > 0x7FFFFFFFu) return out;

    const int cols = static_cast<int>(dims.visibleW / tileSize);
    const int rows = static_cast<int>(dims.visibleH / tileSize);
    if (cols <= 0 || rows <= 0) return out;

    return ComputeSpriteTileUV(
        static_cast<int>(localIcon),
        cols,
        rows,
        static_cast<float>(tileSize),
        static_cast<float>(tileSize),
        static_cast<float>(dims.texW),
        static_cast<float>(dims.texH));
}

bool IsMountModelDescriptor(uint32_t modelId) {
    if (modelId == 0u || modelId == 0xFFFFFFFFu) return false;
    if (((modelId >> 28u) & 0xFu) != 0u) return false;
    const uint32_t fixPart = (modelId >> 20u) & 0xFFu;
    const uint32_t group   = (modelId >> 16u) & 0xFu;
    return (fixPart == 200u) || (group == 8u);
}

ItemSheetMapping MapModelIconToSheet(uint32_t modelId,
                                     uint32_t iconId,
                                     uint8_t iconType) {
    ItemSheetMapping out{};
    if (iconId == 0xFFFFFFFFu) return out;

    // Unit parts route to unitparts.spr (slot 19) using modelId directly as sheet page
    // (CGUIItem::SetIcon sub_5F4B70 C:399319-399326 -> sub_7477F0 C:547771).
    if (iconType == 5u) {
        if (modelId > 0xFFu) return out;
        out.spriteSlot = kSpriteSlotUnitParts;
        out.sheetIndex = static_cast<uint8_t>(modelId);
        out.localIcon  = iconId;
        out.valid      = true;
        return out;
    }

    // Pack descriptor identically to CGUIItem::SetIcon (sub_5F4B70 C:399329).
    const uint32_t packed = (static_cast<uint32_t>(iconType & 0xFu) << 28u) | (modelId & 0x0FFFFFFFu);

    // MountSystem detour (MountSystem.cpp:437-444) intercepts before stock sub_747400.
    if (IsMountModelDescriptor(packed)) {
        out.spriteSlot = kSpriteSlotItem;
        out.sheetIndex = kMountItemSheet;
        out.localIcon  = iconId;
        out.valid      = true;
        return out;
    }

    const uint32_t top   = (packed >> 28u) & 0xFu;
    const uint32_t sub16 = (packed & 0xF0000u) >> 16u; // sub_5F63D0
    const uint32_t sub8  = (packed & 0xFF00u) >> 8u;   // sub_5F63F0

    uint8_t  sheet     = 0u;
    uint32_t localIcon = iconId;

    switch (top) {
        case 0u: {
            switch (sub16) {
                case 0u: {
                    static constexpr uint8_t kArmorSheets[10] = {
                        13, 13, 14, 15, 16, 17, 19, 18, 19, 19
                    };
                    if (sub8 > 9u) return out;
                    sheet = kArmorSheets[sub8];
                    break;
                }
                case 1u: {
                    sheet = (sub8 == 29u || sub8 == 30u || sub8 == 31u) ? 30u : 0u;
                    break;
                }
                case 2u: {
                    if (sub8 == 3u || sub8 == 4u || sub8 == 14u) {
                        sheet = 4u;
                    } else if (sub8 == 13u) {
                        sheet = 34u;
                    } else {
                        sheet = 5u;
                    }
                    break;
                }
                case 3u: {
                    static constexpr uint8_t kMiscSheets[30] = {
                        7,  8,  12, 8,  9,  6,  10, 11, 11, 11,
                        11, 20, 21, 22, 25, 29, 31, 0,  33, 30,
                        30, 30, 35, 36, 37, 8,  8,  8,  8,  8
                    };
                    if (sub8 >= 30u) return out;
                    sheet = kMiscSheets[sub8];
                    // Native overflow rule (sub_747400 C:547702-547706)
                    if (sheet == 12u && localIcon > 0x3FFu) {
                        sheet = 37u;
                        localIcon -= 1024u;
                    }
                    break;
                }
                case 4u: {
                    sheet = (sub8 <= 5u) ? 3u : 23u;
                    break;
                }
                default:
                    return out;
            }
            break;
        }
        case 1u: sheet = kSkillSheet;      break; // Skills (sheet 1)
        case 2u: sheet = kClassSkillSheet; break; // Class Skills / Bullet effects (sheet 26)
        case 3u: sheet = kForceSheet;      break; // Force Spells (sheet 2)
        case 4u: sheet = 24u;              break; // Animus / Recall
        case 6u: sheet = 27u;              break; // Actions / Emotes
        case 7u: sheet = 28u;              break; // Quest Items
        case 8u: sheet = 32u;              break; // Macro Icons
        default: sheet = 0u;               break; // Matches sub_747400 default v20 = 0
    }

    out.spriteSlot = kSpriteSlotItem;
    out.sheetIndex = sheet;
    out.localIcon  = localIcon;
    out.valid      = true;
    return out;
}

uint8_t MapSkillForceEffectCodeToIconType(uint8_t effectCode) {
    // Verified 1:1 with sub_748AB0 (@ 0x00748AB0, C:548458-548481).
    switch (effectCode) {
        case 0u: return 1u; // Skill -> iconType 1 -> item.spr sheet 1
        case 1u: return 3u; // Force -> iconType 3 -> item.spr sheet 2
        case 2u: return 2u; // ClassSkill -> iconType 2 -> item.spr sheet 26
        case 3u: return 2u; // BulletEffect -> iconType 2 -> item.spr sheet 26
        default: return 0u;
    }
}

bool MapSkillForceEffectCodeToSheet(uint8_t effectCode, uint8_t& outSheet) {
    switch (effectCode) {
        case 0u: outSheet = kSkillSheet;      return true; // Skill -> sheet 1
        case 1u: outSheet = kForceSheet;      return true; // Force -> sheet 2
        case 2u: outSheet = kClassSkillSheet; return true; // ClassSkill -> sheet 26
        case 3u: outSheet = kClassSkillSheet; return true; // BulletEffect -> sheet 26
        default: outSheet = 0u;               return false;
    }
}

uint8_t ServerTableToClientKind(uint8_t serverTableCode) {
    return (serverTableCode < 37u) ? kServerTableToClientKind[serverTableCode] : 0xFFu;
}

uint8_t ClientKindToServerTable(uint8_t clientKind) {
    return (clientKind < 37u) ? kClientKindToServerTable[clientKind] : 0xFFu;
}

// ============================================================================
// LIVE NATIVE RESOLUTION
// ============================================================================

ResolvedIcon ResolveItemIcon(uint8_t clientKind, uint16_t itemIndex) {
#ifndef SYNAPTIXCLIENT_EXPORTS
    (void)clientKind;
    (void)itemIndex;
    return ResolvedIcon{};
#else
    if (itemIndex == 0xFFFFu || (clientKind >= kMaxItemTables &&
        clientKind != Synaptix::Mount455::kClientMountTableId)) {
        return ResolvedIcon{};
    }

    const uint32_t cacheKey = (static_cast<uint32_t>(clientKind) << 16u) | itemIndex;

    {
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        const uintptr_t itemSpr = ValidateLiveSpriteSessionLocked();
        if (!itemSpr) return ResolvedIcon{};

        auto it = g_cache.itemIcons.find(cacheKey);
        if (it != g_cache.itemIcons.end()) {
            const ResolvedIcon& cached = it->second;
            if (!cached.valid) return cached;
            if (IsLiveD3D9TextureSafe(static_cast<uintptr_t>(cached.texture))) {
                return cached;
            }
            // Cached texture became invalid unexpectedly; drop stale cache and re-resolve.
            ClearCacheLocked();
            g_cache.cachedItemSprPtr = itemSpr;
        }
    }

    // Resolve record metadata outside cache lock (ItemFormat455Bridge has its own lock/atomics).
    RawItemIconPod rec{};
    bool hasRec = ReadNativeItemRecordSafe(clientKind, itemIndex, rec);
    if (!hasRec) {
        hasRec = TryResolve455MountRecord(clientKind, itemIndex, rec);
    }

    ResolvedIcon resolved{};
    if (hasRec) {
        const ItemSheetMapping mapping = MapModelIconToSheet(rec.modelId, rec.iconId, 0u);
        if (mapping.valid) {
            const uintptr_t sprAddr = ReadSpritePtrSafe(mapping.spriteSlot);
            if (sprAddr) {
                resolved = ResolveSpriteTileInternal(
                    sprAddr, mapping.sheetIndex, mapping.localIcon, kDefaultIconTileSize);
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        const uintptr_t itemSpr = ValidateLiveSpriteSessionLocked();
        if (itemSpr) {
            if (g_cache.itemIcons.size() >= kMaxItemCacheEntries) {
                g_cache.itemIcons.clear();
            }
            g_cache.itemIcons[cacheKey] = resolved;
        }
    }

    return resolved;
#endif
}

ResolvedIcon ResolveServerItemIcon(uint8_t serverTableCode, uint16_t itemIndex) {
    const uint8_t clientKind = ServerTableToClientKind(serverTableCode);
    if (clientKind == 0xFFu) return ResolvedIcon{};
    return ResolveItemIcon(clientKind, itemIndex);
}

ResolvedIcon ResolveItemIconByModel(uint32_t modelId, uint32_t iconId, uint8_t iconType) {
#ifndef SYNAPTIXCLIENT_EXPORTS
    (void)modelId;
    (void)iconId;
    (void)iconType;
    return ResolvedIcon{};
#else
    if (g_deviceLost.load(std::memory_order_acquire)) return ResolvedIcon{};
    if (ReadNativeGameStateSafe() != kGameStateInGame) return ResolvedIcon{};

    const ItemSheetMapping mapping = MapModelIconToSheet(modelId, iconId, iconType);
    if (!mapping.valid) return ResolvedIcon{};
    return ResolveSpriteTile(mapping.spriteSlot, mapping.sheetIndex, mapping.localIcon, kDefaultIconTileSize);
#endif
}

ResolvedIcon ResolveSkillForceIcon(uint8_t effectCode, uint16_t effectIndex) {
#ifndef SYNAPTIXCLIENT_EXPORTS
    (void)effectCode;
    (void)effectIndex;
    return ResolvedIcon{};
#else
    uint8_t sheetIndex = 0u;
    if (!MapSkillForceEffectCodeToSheet(effectCode, sheetIndex)) {
        return ResolvedIcon{};
    }

    const uint32_t cacheKey = (static_cast<uint32_t>(effectCode) << 16u) | effectIndex;

    {
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        const uintptr_t itemSpr = ValidateLiveSpriteSessionLocked();
        if (!itemSpr) return ResolvedIcon{};

        auto it = g_cache.sfIcons.find(cacheKey);
        if (it != g_cache.sfIcons.end()) {
            const ResolvedIcon& cached = it->second;
            if (!cached.valid) return cached;
            if (IsLiveD3D9TextureSafe(static_cast<uintptr_t>(cached.texture))) {
                return cached;
            }
            ClearCacheLocked();
            g_cache.cachedItemSprPtr = itemSpr;
        }
    }

    ResolvedIcon resolved{};
    uint32_t iconId = 0u;
    if (ReadNativeSkillForceIconIdSafe(effectCode, effectIndex, iconId) && iconId != 0xFFFFFFFFu) {
        const uintptr_t sprAddr = ReadSpritePtrSafe(kSpriteSlotItem);
        if (sprAddr) {
            resolved = ResolveSpriteTileInternal(sprAddr, sheetIndex, iconId, kDefaultIconTileSize);
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_cacheMutex);
        const uintptr_t itemSpr = ValidateLiveSpriteSessionLocked();
        if (itemSpr) {
            if (g_cache.sfIcons.size() >= kMaxSfCacheEntries) {
                g_cache.sfIcons.clear();
            }
            g_cache.sfIcons[cacheKey] = resolved;
        }
    }

    return resolved;
#endif
}

ResolvedIcon ResolveSpriteTile(uint8_t spriteSlot,
                               uint8_t sheetIndex,
                               uint32_t localIcon,
                               uint16_t tileSize) {
#ifndef SYNAPTIXCLIENT_EXPORTS
    (void)spriteSlot;
    (void)sheetIndex;
    (void)localIcon;
    (void)tileSize;
    return ResolvedIcon{};
#else
    if (g_deviceLost.load(std::memory_order_acquire)) return ResolvedIcon{};
    if (ReadNativeGameStateSafe() != kGameStateInGame) return ResolvedIcon{};

    const uintptr_t sprAddr = ReadSpritePtrSafe(spriteSlot);
    if (!sprAddr) return ResolvedIcon{};
    return ResolveSpriteTileInternal(sprAddr, sheetIndex, localIcon, tileSize);
#endif
}

// ============================================================================
// PURE ImDrawList RENDERING HELPER (ZERO ImDrawCallback / UserCallback)
// ============================================================================

bool DrawResolvedIcon(ImDrawList* dl,
                      ImVec2 p0, ImVec2 p1,
                      const ResolvedIcon& icon,
                      ImU32 tint) {
    if (!dl || !icon.valid || icon.texture == 0) return false;
    if (p1.x <= p0.x || p1.y <= p0.y) return false;
    if ((tint & IM_COL32_A_MASK) == 0) return false;

    dl->AddImage(MakeTextureRef(icon.texture), p0, p1, icon.uv0, icon.uv1, tint);
    return true;
}

// ============================================================================
// CACHE LIFECYCLE & INVALIDATION
// ============================================================================

void InvalidateCache() {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    ClearCacheLocked();
}

void OnDeviceLost() {
    g_deviceLost.store(true, std::memory_order_release);
    InvalidateCache();
}

void OnDeviceReset() {
    InvalidateCache();
    g_deviceLost.store(false, std::memory_order_release);
}

void Shutdown() {
    OnDeviceLost();
}

void ObserveGameState(int gameState) {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    if (gameState != kGameStateInGame) {
        if (g_cache.lastGameState == kGameStateInGame ||
            !g_cache.itemIcons.empty() || !g_cache.sfIcons.empty() ||
            g_cache.cachedItemSprPtr != 0) {
            ClearCacheLocked();
        }
    }
    g_cache.lastGameState = gameState;
}

size_t GetCachedEntryCount() {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    return g_cache.itemIcons.size() + g_cache.sfIcons.size();
}

} // namespace NativeIconProvider
} // namespace UI
