#include "net/codecs/CodecsWave8.h"

#include "net/codecs/CodecHelpers.h"
#include "net/wire/WireWave8.h"

#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

namespace
{
void SecureWipeBytes(void* ptr, std::size_t bytes) noexcept
{
    auto* volatile p = static_cast<volatile std::uint8_t*>(ptr);
    for (std::size_t i = 0; i < bytes; ++i)
    {
        p[i] = 0;
    }
}
} // namespace

// [3, 37] InitMsg_PlayerRevivalRequest_clzo — sub_558910 (RF_Online_415.bin.c:323918)
core::Result<std::vector<std::uint8_t>> EncodePlayerRevivalRequest()
{
    return std::vector<std::uint8_t>{};
}

// [21, 9] AccountMsg_PushCloseRequest_cllo — sub_55A640 (RF_Online_415.bin.c:324816)
core::Result<std::vector<std::uint8_t>> EncodePushCloseRequest(std::string_view accountId, std::string_view password)
{
    if (accountId.empty() || accountId.size() >= sizeof(wire::PushCloseRequestClo::id))
    {
        return core::MakeError(std::format("PushCloseRequest[21,9].accountId: invalid length {} (max {})",
                                           accountId.size(), sizeof(wire::PushCloseRequestClo::id) - 1));
    }
    // Native client copies password via sub_5C2880(&Src[51], pw, 0x21u) into an 88-byte zero-filled buffer.
    constexpr std::size_t kMaxNativePasswordLen = 0x21u - 1u;
    if (password.empty() || password.size() > kMaxNativePasswordLen)
    {
        return core::MakeError(
            std::format("PushCloseRequest[21,9].password: invalid length {} (max {})", password.size(), kMaxNativePasswordLen));
    }

    wire::PushCloseRequestClo pkt{};
    std::memcpy(pkt.id, accountId.data(), accountId.size());
    std::memcpy(pkt.pw, password.data(), password.size());
    auto out = SerializeStruct(pkt);
    SecureWipeBytes(&pkt, sizeof(pkt));
    return out;
}

// [3, 41] InitMsg_ExitWorldRequest_clzo — sub_55E850 (RF_Online_415.bin.c:326853)
core::Result<std::vector<std::uint8_t>> EncodeExitWorldRequest()
{
    return std::vector<std::uint8_t>{};
}

// [13, 36] InitMsg_MacroRequest_clzo — sub_55F160 (RF_Online_415.bin.c:327223)
// Exact 954-byte layout match with wire::MacroDownloadWire ([3, 50]).
core::Result<std::vector<std::uint8_t>> EncodeInitMacroRequest(const MacroDownloadEvent& macroData)
{
    return EncodeMacroDownloadResult(macroData);
}

// [13, 103] UIMsg_PatriarchShoutMsgLoadRequest_clzo — sub_55F3B0 (RF_Online_415.bin.c:327298)
core::Result<std::vector<std::uint8_t>> EncodePatriarchShoutMsgLoadRequest(std::uint8_t flag, std::string_view message)
{
    wire::PatriarchShoutMsgLoadReqClzo pkt{};
    pkt.flag = flag;
    if (auto rc = CopyFixedField(pkt.message, message, "PatriarchShoutMsgLoadRequest[13,103].message", true); !rc)
    {
        return rc.GetError();
    }
    return SerializeStruct(pkt);
}

// [13, 115] Patriarch candidate pledge — sub_55F4E0 (RF_Online_415.bin.c:327328) / sub_55F6C0 (.c:327384)
core::Result<std::vector<std::uint8_t>> EncodePatriarchCandidatePledgeRequest(
    std::uint8_t mode, std::string_view characterName, std::string_view pledgeText)
{
    if (pledgeText.size() > wire::kMaxPatriarchPledgeLength)
    {
        return core::MakeError(std::format("PatriarchCandidatePledge[13,115].pledgeText: length {} exceeds max {}",
                                           pledgeText.size(), wire::kMaxPatriarchPledgeLength));
    }

    wire::PatriarchPledgeHeaderClzo hdr{};
    hdr.mode = mode;
    hdr.pledgeLength = static_cast<std::uint16_t>(pledgeText.size());
    if (auto rc = CopyFixedField(hdr.characterName, characterName,
                                 "PatriarchCandidatePledge[13,115].characterName", false);
        !rc)
    {
        return rc.GetError();
    }

    std::vector<std::uint8_t> out(sizeof(hdr) + pledgeText.size());
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    if (!pledgeText.empty())
    {
        std::memcpy(out.data() + sizeof(hdr), pledgeText.data(), pledgeText.size());
    }
    return out;
}

} // namespace synaptix::net
