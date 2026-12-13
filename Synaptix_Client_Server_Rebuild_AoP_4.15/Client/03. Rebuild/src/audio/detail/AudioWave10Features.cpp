#include "audio/detail/AudioInternal.h"

#include <algorithm>

namespace synaptix::audio
{
// CUnitProc MAU model-156 thruster audio (sub_764790 .c:562455..L562535: 101508 loop, 101504 burst, 101505 impact).
std::uint32_t AudioEngine::ResolveMauModel156ThrusterSoundId(std::uint8_t phase) const noexcept
{
    if (phase == 1u)
    {
        return kMau156ThrusterBurstSoundId; // 0x18C80 (L562492)
    }
    if (phase == 2u)
    {
        return kMau156SiegeImpactSoundId; // 0x18C81 (L562494)
    }
    return kMau156ThrusterLoopSoundId; // 101508 / 0x18C84 (L562475)
}

bool AudioEngine::UpdateMauModel156ThrusterAudio(std::uint32_t modelCode, bool thrusterActive,
                                                 const core::Vec3& unitPos, const core::Vec3& listenerPos,
                                                 float nowSec, float thrustIntensity)
{
    const float sfxGain = EffectiveSfxGain();
    const float atten = ComputeSpatialAttenuation(unitPos, listenerPos);
    const float clampedThrust = std::clamp(thrustIntensity, 0.0f, 1.5f);
    const float finalGain = detail::Clamp01(atten * sfxGain * clampedThrust * screenFadeGain_);
    const bool shouldPlay = (modelCode == 156u) && thrusterActive && (finalGain > 0.001f);

    if (!shouldPlay)
    {
        if (mau156ThrusterActive_)
        {
            mau156ThrusterActive_ = false;
            if (backend_ != nullptr)
            {
                (void)backend_->StopVoiceBySoundId(kMau156ThrusterLoopSoundId);
            }
        }
        return false;
    }

    const float pan = ComputeStereoPan(listenerPos, listenerRight_, unitPos);
    lastStereoPan_ = pan;
    if (!mau156ThrusterActive_)
    {
        mau156ThrusterActive_ = true;
        TouchCache(kMau156ThrusterLoopSoundId);
        lastPlayedAtSec_[kMau156ThrusterLoopSoundId] = nowSec;
        lastTriggeredSoundId_ = kMau156ThrusterLoopSoundId;
        ++voicesTriggered_;
        if (ResolveAndCacheSample(kMau156ThrusterLoopSoundId) && backend_ != nullptr && backend_->active)
        {
            if (const auto dit = backend_->decodedCache.find(kMau156ThrusterLoopSoundId);
                dit != backend_->decodedCache.end())
            {
                backend_->SubmitSample(kMau156ThrusterLoopSoundId, dit->second, finalGain, pan, /*loop*/ true);
            }
        }
    }
    else if (backend_ != nullptr && backend_->active)
    {
        backend_->UpdateVoiceMix(kMau156ThrusterLoopSoundId, finalGain, pan);
    }
    return true;
}

bool AudioEngine::PlayMauModel156ThrusterBurstSound(bool isSiegeImpact, const core::Vec3& unitPos,
                                                    const core::Vec3& listenerPos, float nowSec)
{
    const std::uint32_t soundId = ResolveMauModel156ThrusterSoundId(isSiegeImpact ? 2u : 1u);
    return Play3dSoundWithPriority(soundId, unitPos, listenerPos, nowSec, 0.65f, VoicePriority::Skill);
}

// UnmannedMiner::OreInventory UI feedback SFX (sub_5044F0 .c:278343).
std::uint32_t AudioEngine::ResolveOreInventoryCueSoundId(OreInventoryCueKind kind) const noexcept
{
    switch (kind)
    {
    case OreInventoryCueKind::SelectSlot: return static_cast<std::uint32_t>(UiSoundId::SlotSelect);
    case OreInventoryCueKind::SplitStack: return static_cast<std::uint32_t>(UiSoundId::ItemHold);
    case OreInventoryCueKind::MoveOrMerge: return static_cast<std::uint32_t>(UiSoundId::EquipItem);
    case OreInventoryCueKind::ProcessStart: return static_cast<std::uint32_t>(UiSoundId::AutoMineDrill);
    case OreInventoryCueKind::ProcessResult: return static_cast<std::uint32_t>(UiSoundId::LootItem);
    case OreInventoryCueKind::InventoryFull: return static_cast<std::uint32_t>(UiSoundId::ActionDenied);
    default: return static_cast<std::uint32_t>(UiSoundId::SlotSelect);
    }
}

bool AudioEngine::PlayOreInventoryCueSound(OreInventoryCueKind kind, float nowSec)
{
    return PlayUiSound(static_cast<UiSoundId>(ResolveOreInventoryCueSoundId(kind)), nowSec);
}

// CGUICashShopBasketWindow UI feedback SFX (sub_65B630 .c:448028).
std::uint32_t AudioEngine::ResolveCashShopBasketCueSoundId(CashShopBasketCueKind kind) const noexcept
{
    switch (kind)
    {
    case CashShopBasketCueKind::AddItem: return static_cast<std::uint32_t>(UiSoundId::EquipItem);
    case CashShopBasketCueKind::RemoveItem: return static_cast<std::uint32_t>(UiSoundId::CancelBack);
    case CashShopBasketCueKind::CheckoutSuccess: return static_cast<std::uint32_t>(UiSoundId::CashShopSuccess);
    case CashShopBasketCueKind::GiftSent: return static_cast<std::uint32_t>(UiSoundId::QuestComplete);
    case CashShopBasketCueKind::CheckoutDenied: return static_cast<std::uint32_t>(UiSoundId::ActionDenied);
    default: return static_cast<std::uint32_t>(UiSoundId::ButtonClick);
    }
}

bool AudioEngine::PlayCashShopBasketCueSound(CashShopBasketCueKind kind, float nowSec)
{
    const bool played = PlayUiSound(static_cast<UiSoundId>(ResolveCashShopBasketCueSoundId(kind)), nowSec);
    if (played && (kind == CashShopBasketCueKind::CheckoutSuccess || kind == CashShopBasketCueKind::GiftSent))
    {
        TriggerBgmDuck(AudioDuckReason::LevelUpFanfare);
    }
    return played;
}

// CQBI_Processor<QBI_CURSOR_DATA> tutorial cursor feedback SFX (sub_426990 .c:151631).
std::uint32_t AudioEngine::ResolveQbiCursorCueSoundId(QbiCursorCueKind kind) const noexcept
{
    switch (kind)
    {
    case QbiCursorCueKind::ShowPointer: return static_cast<std::uint32_t>(UiSoundId::PartyTargetMark);
    case QbiCursorCueKind::TargetHover: return static_cast<std::uint32_t>(UiSoundId::SlotSelect);
    case QbiCursorCueKind::ClickConfirm: return static_cast<std::uint32_t>(UiSoundId::ButtonClick);
    case QbiCursorCueKind::StepMismatch: return static_cast<std::uint32_t>(UiSoundId::ActionDenied);
    default: return static_cast<std::uint32_t>(UiSoundId::ButtonClick);
    }
}

bool AudioEngine::PlayQbiCursorCueSound(QbiCursorCueKind kind, float nowSec)
{
    return PlayUiSound(static_cast<UiSoundId>(ResolveQbiCursorCueSoundId(kind)), nowSec);
}
} // namespace synaptix::audio
