#include "core/Globals.h"
#include "mods/NpcBuffer.h"
#include "core/SafeRead.h"
#include "hooks/NpcButtonHook.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Mods {

namespace {

// Verified RF_Online_415.bin client VAs
constexpr uintptr_t kAddrNetMgrPtr    = 0x027BB994; // CNetworkMgr*
constexpr uintptr_t kAddrAvatarPtr    = 0x027BB9A0; // CAvatar* (sub_654D90: mov ecx, [0x027BB9A0])
constexpr uintptr_t kAddrGameDataPtr  = 0x027BB9D0; // CCharacterDataMgr* / CGameData* (sub_5D7540)
constexpr uintptr_t kOffAvatarRaceSex = 0x4040;     // sub_419730: return this[16448] / 2
constexpr uintptr_t kVaSendNetMessage = 0x00553C40; // sub_553C40
constexpr uintptr_t kVaPrintSystemMsg = 0x005C1760; // sub_5C1760

// Verified CCharacterDataMgr / SkillForce.edf + NDSkillForce.edf offsets (sub_5D7540, sub_41F5B0, sub_41F6E0)
constexpr size_t kOffSfTableForce      = 48u;  // +0x30 Block 0 (Force)
constexpr size_t kOffSfTableSkill      = 60u;  // +0x3C Block 1 (Skill)
constexpr size_t kOffSfTableClassSkill = 72u;  // +0x48 Block 2 (ClassSkill)
constexpr size_t kOffSfTableBullet     = 84u;  // +0x54 Block 3 (BulletEffect)
constexpr size_t kOffSfRecDescription  = 524u; // +0x20C const char* szDescription
constexpr size_t kMinSfDescStride      = 528u;
constexpr size_t kMaxDescriptionLen    = 220u;

using tSendNetMessage = int (__thiscall*)(void* pThis, int nChannel, unsigned char* pHdr2,
                                          char* pPayload, int nSize, int nUnused);
using tPrintSystemMsg = void (__cdecl*)(const char* msg);

#ifdef SYNAPTIXCLIENT_EXPORTS
// POD-only SEH helper (zero C++ unwind objects inside __try) that safely reads
// SF_DATA::szDescription (+0x20C) from live g_pGameData (0x027BB9D0).
bool ReadNativeSkillForceDescPod(uint8_t effectCode, uint16_t effectIndex,
                                 char* outBuf, size_t outCap) {
    if (!outBuf || outCap < 2u) return false;
    outBuf[0] = '\0';

    size_t tableOffset = 0;
    switch (effectCode) {
        case NpcBufferProtocol::EffectCodeSkill:      tableOffset = kOffSfTableSkill;      break;
        case NpcBufferProtocol::EffectCodeForce:      tableOffset = kOffSfTableForce;      break;
        case NpcBufferProtocol::EffectCodeClassSkill: tableOffset = kOffSfTableClassSkill; break;
        case 3u:                                      tableOffset = kOffSfTableBullet;     break;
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
        if (effectIndex >= count || stride < kMinSfDescStride || !base) return false;

        const uint64_t byteOff = static_cast<uint64_t>(effectIndex) * static_cast<uint64_t>(stride);
        if (byteOff >= 0x10000000ULL) return false;

        const uintptr_t recAddr = base + static_cast<uintptr_t>(byteOff);
        if (SafeRead::IsBad(reinterpret_cast<const void*>(recAddr), kMinSfDescStride)) return false;

        const uintptr_t descAddr = *reinterpret_cast<const uintptr_t*>(recAddr + kOffSfRecDescription);
        if (!descAddr) return false;

        const size_t avail = SafeRead::Room(descAddr);
        if (avail == 0u) return false;

        const size_t maxRead = (avail < (outCap - 1u)) ? avail : (outCap - 1u);
        const auto* src = reinterpret_cast<const char*>(descAddr);
        size_t len = 0u;
        while (len < maxRead && src[len] != '\0') {
            outBuf[len] = src[len];
            ++len;
        }
        outBuf[len] = '\0';
        return len > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outBuf[0] = '\0';
        return false;
    }
}
#endif // SYNAPTIXCLIENT_EXPORTS

bool EqualsNoCaseTrimmed(const char* input, const char* target) {
    if (!input || !target) return false;
    while (*input == ' ' || *input == '\t') ++input;
    while (*input && *target) {
        char a = (*input >= 'A' && *input <= 'Z') ? static_cast<char>(*input + 32) : *input;
        char b = (*target >= 'A' && *target <= 'Z') ? static_cast<char>(*target + 32) : *target;
        if (a != b) return false;
        ++input;
        ++target;
    }
    if (*target != '\0') return false;
    while (*input == ' ' || *input == '\t' || *input == '\r' || *input == '\n') ++input;
    return *input == '\0';
}

} // namespace

NpcBuffer& NpcBuffer::Get() {
    static NpcBuffer instance;
    return instance;
}

bool NpcBuffer::IsSlashBufferCommand(const char* chatText) {
    return EqualsNoCaseTrimmed(chatText, "/buffer") ||
           EqualsNoCaseTrimmed(chatText, "/npcbuff") ||
           EqualsNoCaseTrimmed(chatText, "/npcbuffer");
}

std::string NpcBuffer::SanitizeNativeDescription(const char* raw) {
    if (!raw || !raw[0]) return std::string();

    std::string out;
    out.reserve((std::min)(std::strlen(raw), kMaxDescriptionLen));

    bool prevSpace = true;
    bool prevNewline = false;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(raw);
         *p != '\0' && out.size() < kMaxDescriptionLen; ++p) {
        const unsigned char c = *p;
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            while (!out.empty() && out.back() == ' ') out.pop_back();
            if (!out.empty() && !prevNewline) {
                out.push_back('\n');
                prevNewline = true;
                prevSpace = true;
            }
            continue;
        }
        if (c == ' ' || c == '\t') {
            if (!prevSpace && !out.empty()) {
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }
        if (c < 0x20u || c == 0x7Fu) {
            continue;
        }
        out.push_back(static_cast<char>(c));
        prevSpace = false;
        prevNewline = false;
    }

    while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) {
        out.pop_back();
    }
    return out;
}

std::string NpcBuffer::ResolveNativeBuffDescription(uint8_t effectCode, uint16_t effectIndex) {
#ifndef SYNAPTIXCLIENT_EXPORTS
    (void)effectCode;
    (void)effectIndex;
    return std::string();
#else
    char rawBuf[256] = {};
    if (!ReadNativeSkillForceDescPod(effectCode, effectIndex, rawBuf, sizeof(rawBuf))) {
        return std::string();
    }
    return SanitizeNativeDescription(rawBuf);
#endif
}

void NpcBuffer::Init() {
    m_state = UI::NpcBufferWindow::State{};
    m_npcIndex = NpcBufferProtocol::UnknownNpcIndex;
    m_swallowNextEscUp = false;
    m_lastFrameMs = 0;
    if (IsEnabled()) {
        RegisterButtonHandler();
    }
}

void NpcBuffer::Shutdown() {
    UnregisterButtonHandler();
    Close();
}

void NpcBuffer::SetEnabled(bool enabled) {
    IClientMod::SetEnabled(enabled);
    if (enabled) {
        RegisterButtonHandler();
    } else {
        UnregisterButtonHandler();
        Close();
    }
}

void NpcBuffer::RegisterButtonHandler() {
    if (m_registered) return;
    const bool ok = Hooks::NpcButtonHook::RegisterHandler(
        Hooks::NpcButtonHook::ButtonIdNpcBuffer,
        [this](const Hooks::NpcButtonHook::NpcButtonContext& ctx) {
            if (!IsEnabled()) return false;
            return OpenFromNpc(ctx.npcSerial, NpcBufferProtocol::UnknownNpcIndex);
        });
    m_registered = ok;
}

void NpcBuffer::UnregisterButtonHandler() {
    if (!m_registered) return;
    Hooks::NpcButtonHook::UnregisterHandler(Hooks::NpcButtonHook::ButtonIdNpcBuffer);
    m_registered = false;
}

uint8_t NpcBuffer::ReadLocalPlayerRace() {
    const auto* avatarSlot = reinterpret_cast<void* const*>(kAddrAvatarPtr);
    if (SafeRead::IsBad(avatarSlot, sizeof(void*))) {
        return 0;
    }
    void* pAvatar = *avatarSlot;
    if (!pAvatar || SafeRead::IsBad(static_cast<const uint8_t*>(pAvatar) + kOffAvatarRaceSex, 1)) {
        return 0;
    }
    const uint8_t raceSex = *(static_cast<const uint8_t*>(pAvatar) + kOffAvatarRaceSex);
    return (raceSex <= 4) ? static_cast<uint8_t>(raceSex / 2) : 0;
}

void NpcBuffer::PrintSystemNotice(const char* msg) {
    if (!msg || !msg[0]) return;
    auto fnPrint = reinterpret_cast<tPrintSystemMsg>(kVaPrintSystemMsg);
    fnPrint(msg);
}

void NpcBuffer::SetNotice(UI::NpcBufferWindow::NoticeTone tone, const char* msg, float durationSec) {
    m_state.noticeTone   = tone;
    m_state.noticeText   = msg ? msg : "";
    m_state.noticeExpire = m_state.clockSec + durationSec;
}

bool NpcBuffer::OpenFromNpc(uint32_t npcSerial, uint16_t npcIndex) {
    if (!IsEnabled()) return false;
    m_state.open          = true;
    m_state.loading       = true;
    m_state.gmTestMode    = false;
    m_state.anchorApplied = false;
    m_state.npcSerial     = npcSerial;
    m_state.playerRace    = ReadLocalPlayerRace();
    m_state.noticeTone    = UI::NpcBufferWindow::NoticeTone::None;
    m_state.noticeText.clear();
    m_swallowNextEscUp = false;
    m_npcIndex = npcIndex;

    SendRequest(NpcBufferProtocol::Op::CatalogQuery, 0, 0);
    return true;
}

bool NpcBuffer::OpenSlashTest() {
    if (!IsEnabled()) return false;
    m_state.open          = true;
    m_state.loading       = true;
    m_state.gmTestMode    = true;
    m_state.anchorApplied = false;
    m_state.npcSerial     = 0;
    m_state.playerRace    = ReadLocalPlayerRace();
    m_state.noticeTone    = UI::NpcBufferWindow::NoticeTone::None;
    m_state.noticeText.clear();
    m_swallowNextEscUp = false;
    m_npcIndex = NpcBufferProtocol::UnknownNpcIndex;

    SendRequest(NpcBufferProtocol::Op::CatalogQuery, 0, 0);
    return true;
}

void NpcBuffer::Close() {
    m_state.open          = false;
    m_state.loading       = false;
    m_state.anchorApplied = false;
    m_state.rows.clear();
    m_state.noticeTone    = UI::NpcBufferWindow::NoticeTone::None;
    m_state.noticeText.clear();
    m_swallowNextEscUp    = false;
}

void NpcBuffer::SendRequest(NpcBufferProtocol::Op op, uint16_t buffKey, uint8_t level) {
    const auto* netMgrSlot = reinterpret_cast<void* const*>(kAddrNetMgrPtr);
    if (SafeRead::IsBad(netMgrSlot, sizeof(void*))) {
        SetNotice(UI::NpcBufferWindow::NoticeTone::Error, "Network manager unavailable.");
        return;
    }
    void* pNetMgr = *netMgrSlot;
    if (!pNetMgr || SafeRead::IsBad(pNetMgr, 8)) {
        SetNotice(UI::NpcBufferWindow::NoticeTone::Error, "Network manager unavailable.");
        return;
    }

    NpcBufferProtocol::RequestPacket req{};
    req.byOp        = static_cast<uint8_t>(op);
    req.byFlags     = m_state.gmTestMode ? NpcBufferProtocol::ReqFlagGmTestMode : 0;
    req.wNpcIndex   = m_npcIndex;
    req.dwNpcSerial = m_state.npcSerial;
    req.wBuffKey    = buffKey;
    req.byLevel     = level;
    req.byReserved  = 0;

    unsigned char hdr[2] = {
        NpcBufferProtocol::PacketType0,
        NpcBufferProtocol::PacketSubRequest,
    };

    auto fnSend = reinterpret_cast<tSendNetMessage>(kVaSendNetMessage);
    fnSend(pNetMgr, 0, hdr, reinterpret_cast<char*>(&req), static_cast<int>(sizeof(req)), 0);
}

void NpcBuffer::HandleCatalogReply(const NpcBufferProtocol::ReplyHeader& hdr,
                                   const NpcBufferProtocol::CatalogEntry* entries) {
    m_state.loading         = false;
    m_state.premiumRequired = (hdr.byFlags & NpcBufferProtocol::RepFlagPremiumReq) != 0;
    m_state.isCharged       = (hdr.byFlags & NpcBufferProtocol::RepFlagCharged) != 0;
    m_state.playerIsPremium = (hdr.byFlags & NpcBufferProtocol::RepFlagIsPremium) != 0;
    m_state.currency        = static_cast<NpcBufferProtocol::Currency>(hdr.byCurrency);
    m_state.playerRace      = ReadLocalPlayerRace();

    const auto res = static_cast<NpcBufferProtocol::Result>(hdr.byResult);
    if (res != NpcBufferProtocol::Result::Ok) {
        m_state.rows.clear();
        const char* errMsg = NpcBufferProtocol::ResultMessage(res);
        SetNotice(UI::NpcBufferWindow::NoticeTone::Error, errMsg, 5.0f);
        PrintSystemNotice(errMsg);
        if (res == NpcBufferProtocol::Result::Disabled ||
            res == NpcBufferProtocol::Result::NpcInvalid) {
            m_state.open = false;
        }
        return;
    }

    m_state.open = true;
    m_state.rows.clear();
    m_state.rows.reserve(hdr.byCount);
    const uint8_t raceBit = NpcBufferProtocol::RaceToBit(m_state.playerRace);

    for (uint8_t i = 0; i < hdr.byCount && entries; ++i) {
        const NpcBufferProtocol::CatalogEntry& src = entries[i];
        if (raceBit != 0 && src.byRaceMask != 0 && (src.byRaceMask & raceBit) == 0) {
            continue;
        }
        UI::NpcBufferWindow::BuffRow row{};
        row.buffKey     = src.wBuffKey;
        row.effectCode  = NpcBufferProtocol::UnpackEffectCode(src.wBuffKey);
        row.effectIndex = NpcBufferProtocol::UnpackEffectIndex(src.wBuffKey);
        row.level       = NpcBufferProtocol::ClampBuffLevel(src.byLevel);
        row.raceMask    = src.byRaceMask;
        row.currency    = static_cast<NpcBufferProtocol::Currency>(src.byCurrency);
        row.cost        = src.dwCost;
        row.durationSec = src.wDurationSec;

        char safeName[NpcBufferProtocol::MaxBuffNameLen + 1] = {};
        std::memcpy(safeName, src.szName, NpcBufferProtocol::MaxBuffNameLen);
        row.name = safeName[0] ? safeName : "Enhancement";
        row.description = ResolveNativeBuffDescription(row.effectCode, row.effectIndex);
        m_state.rows.push_back(std::move(row));
    }
}

void NpcBuffer::HandleBuyReply(const NpcBufferProtocol::ReplyHeader& hdr) {
    const auto res = static_cast<NpcBufferProtocol::Result>(hdr.byResult);
    if (res == NpcBufferProtocol::Result::Ok) {
        char buf[128];
        const std::string dur = UI::NpcBufferWindow::FormatDuration(hdr.wDurationSec);
        std::snprintf(buf, sizeof(buf), "Enhancement applied (Lv %u, %s).",
                      static_cast<unsigned>(hdr.byLevel), dur.c_str());
        SetNotice(UI::NpcBufferWindow::NoticeTone::Success, buf, 4.0f);
        PrintSystemNotice(buf);
    } else {
        const char* errMsg = NpcBufferProtocol::ResultMessage(res);
        const auto tone = (res == NpcBufferProtocol::Result::RateLimited)
            ? UI::NpcBufferWindow::NoticeTone::Warning
            : UI::NpcBufferWindow::NoticeTone::Error;
        SetNotice(tone, errMsg, 4.5f);
        PrintSystemNotice(errMsg);
    }
}

bool NpcBuffer::OnIncomingPacket(uint8_t type0, uint8_t type1, const char* payload, int payloadSize) {
    // Session teardown / lobby transition -> close window cleanly without swallowing native msg
    if ((type0 == 1 && type1 == 7) ||
        (type0 == 3 && type1 == 4) ||
        (type0 == 3 && type1 == 42)) {
        Close();
        return false;
    }

    if (type0 != NpcBufferProtocol::PacketType0 ||
        type1 != NpcBufferProtocol::PacketSubReply) {
        return false;
    }

    // Always swallow [17, 116] so CNetMsgProcessor_Assist never logs "Unknown Message".
    if (!payload || payloadSize < static_cast<int>(sizeof(NpcBufferProtocol::ReplyHeader))) {
        return true;
    }

    NpcBufferProtocol::ReplyHeader hdr{};
    const NpcBufferProtocol::CatalogEntry* entries = nullptr;
    if (!NpcBufferProtocol::ParseReplyPayload(payload, static_cast<size_t>(payloadSize), hdr, entries)) {
        return true;
    }

    if (static_cast<NpcBufferProtocol::Op>(hdr.byOp) == NpcBufferProtocol::Op::CatalogQuery) {
        HandleCatalogReply(hdr, entries);
    } else {
        HandleBuyReply(hdr);
    }
    return true;
}

bool NpcBuffer::OnOutgoingPacket(int channel, const unsigned char* hdr2, const char* payload, int size) {
    if (!IsEnabled() || channel != 0 || !hdr2 || !payload || size < 2) {
        return false;
    }
    // Normal circle chat C2S [2, 2]: _chat_circle_request_clzo { uint8_t bySize; char wszChatData[256]; }
    if (hdr2[0] == 2 && hdr2[1] == 2) {
        const uint8_t len = static_cast<uint8_t>(payload[0]);
        if (len >= 7 && len < 255 && (1 + static_cast<int>(len)) <= size) {
            char text[256] = {};
            std::memcpy(text, payload + 1, len);
            if (IsSlashBufferCommand(text)) {
                OpenSlashTest();
                return true; // Swallow so "/buffer" is not broadcast to local chat
            }
        }
    }
    return false;
}

bool NpcBuffer::HandleWndProc(HWND /*hWnd*/, UINT uMsg, WPARAM wParam, LPARAM /*lParam*/) {
    if (!IsEnabled()) {
        m_swallowNextEscUp = false;
        return false;
    }
    if (uMsg == WM_KEYUP && wParam == VK_ESCAPE && m_swallowNextEscUp) {
        m_swallowNextEscUp = false;
        return true; // Swallow matching key-up after ESC closed the buffer window
    }
    if (!m_state.open) return false;
    if (uMsg == WM_KEYDOWN && wParam == VK_ESCAPE) {
        Close();
        m_swallowNextEscUp = true;
        return true; // Swallow Escape so native system menu does not open at the same time
    }
    return false;
}

void NpcBuffer::Render(int gameState) {
    if (!IsEnabled()) return;
    if (gameState != 20) {
        if (m_state.open) Close();
        return;
    }
    if (!m_state.open) return;

    const uint64_t nowMs = GetTickCount64();
    const float dtSec = (m_lastFrameMs != 0 && nowMs >= m_lastFrameMs)
        ? static_cast<float>(nowMs - m_lastFrameMs) * 0.001f
        : 0.016f;
    m_lastFrameMs = nowMs;

    UI::NpcBufferWindow::Actions actions{};
    actions.onPurchase = [this](uint16_t buffKey, uint8_t level) {
        SendRequest(NpcBufferProtocol::Op::BuyBuff, buffKey, level);
    };
    actions.onRefresh = [this]() {
        m_state.loading = true;
        SendRequest(NpcBufferProtocol::Op::CatalogQuery, 0, 0);
    };
    actions.onClose = [this]() {
        Close();
    };

    UI::NpcBufferWindow::Render(m_state, actions, dtSec, nowMs);
}

} // namespace Mods
