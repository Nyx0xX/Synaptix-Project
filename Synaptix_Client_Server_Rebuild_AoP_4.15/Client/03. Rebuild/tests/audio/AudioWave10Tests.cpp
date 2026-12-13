#include "TestHarness.h"

#include "audio/AudioEngine.h"

#include <array>
#include <cstdint>

namespace synaptix::audio::tests
{
SYN_TEST(AudioEngine, Wave10Mau156ThrusterOreInventoryCashShopBasketAndQbiCursorSfx)
{
    // 1. CUnitProc MAU model-156 thruster audio (101508/101504/101505 sub_764790)
    {
        AudioEngine engine;
        const core::Vec3 ear{0.0f, 0.0f, 0.0f};
        const core::Vec3 nearPos{25.0f, 0.0f, 0.0f};
        const core::Vec3 farPos{450.0f, 0.0f, 0.0f};

        // Non-156 model does not engage 101508 thruster loop
        SYN_CHECK(!engine.UpdateMauModel156ThrusterAudio(100u, true, nearPos, ear, 1.0f));
        SYN_CHECK(!engine.IsMauModel156ThrusterActive());

        // Model 156 engages 101508 thruster loop in range and stops cleanly out of range or when off
        SYN_CHECK(engine.UpdateMauModel156ThrusterAudio(156u, true, nearPos, ear, 1.2f, 1.0f));
        SYN_CHECK(engine.IsMauModel156ThrusterActive());
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), kMau156ThrusterLoopSoundId);

        SYN_CHECK(!engine.UpdateMauModel156ThrusterAudio(156u, true, farPos, ear, 1.5f, 1.0f));
        SYN_CHECK(!engine.IsMauModel156ThrusterActive());

        SYN_CHECK(engine.UpdateMauModel156ThrusterAudio(156u, true, nearPos, ear, 1.8f, 0.8f));
        SYN_CHECK(engine.IsMauModel156ThrusterActive());
        SYN_CHECK(!engine.UpdateMauModel156ThrusterAudio(156u, false, nearPos, ear, 2.0f, 0.0f));
        SYN_CHECK(!engine.IsMauModel156ThrusterActive());

        // Model 156 burst (101504) & siege/land impact (101505)
        SYN_CHECK(engine.PlayMauModel156ThrusterBurstSound(false, nearPos, ear, 2.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), kMau156ThrusterBurstSoundId);
        SYN_CHECK(engine.PlayMauModel156ThrusterBurstSound(true, nearPos, ear, 2.6f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), kMau156SiegeImpactSoundId);
        engine.Step(1.0f);

        // 2. OreInventory UI feedback SFX (sub_5044F0)
        SYN_CHECK(engine.PlayOreInventoryCueSound(OreInventoryCueKind::SelectSlot, 4.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::SlotSelect));
        SYN_CHECK(engine.PlayOreInventoryCueSound(OreInventoryCueKind::SplitStack, 4.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ItemHold));
        SYN_CHECK(engine.PlayOreInventoryCueSound(OreInventoryCueKind::MoveOrMerge, 4.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::EquipItem));
        SYN_CHECK(engine.PlayOreInventoryCueSound(OreInventoryCueKind::ProcessStart, 4.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::AutoMineDrill));
        SYN_CHECK(engine.PlayOreInventoryCueSound(OreInventoryCueKind::ProcessResult, 4.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::LootItem));
        SYN_CHECK(engine.PlayOreInventoryCueSound(OreInventoryCueKind::InventoryFull, 4.5f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ActionDenied));
        engine.Step(1.0f);

        // 3. CashShopBasket UI feedback SFX (sub_65B630)
        SYN_CHECK(engine.PlayCashShopBasketCueSound(CashShopBasketCueKind::AddItem, 6.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::EquipItem));
        SYN_CHECK(engine.PlayCashShopBasketCueSound(CashShopBasketCueKind::RemoveItem, 6.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CancelBack));
        SYN_CHECK(engine.PlayCashShopBasketCueSound(CashShopBasketCueKind::CheckoutSuccess, 6.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::CashShopSuccess));
        SYN_CHECK(engine.DuckingState().active);
        SYN_CHECK(engine.PlayCashShopBasketCueSound(CashShopBasketCueKind::GiftSent, 6.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::QuestComplete));
        SYN_CHECK(engine.PlayCashShopBasketCueSound(CashShopBasketCueKind::CheckoutDenied, 6.4f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ActionDenied));
        engine.Step(1.0f);

        // 4. QBI_CURSOR UI feedback SFX (sub_426990)
        SYN_CHECK(engine.PlayQbiCursorCueSound(QbiCursorCueKind::ShowPointer, 8.0f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::PartyTargetMark));
        SYN_CHECK(engine.PlayQbiCursorCueSound(QbiCursorCueKind::TargetHover, 8.1f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::SlotSelect));
        SYN_CHECK(engine.PlayQbiCursorCueSound(QbiCursorCueKind::ClickConfirm, 8.2f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ButtonClick));
        SYN_CHECK(engine.PlayQbiCursorCueSound(QbiCursorCueKind::StepMismatch, 8.3f));
        SYN_CHECK_EQ(engine.LastTriggeredSoundId(), static_cast<std::uint32_t>(UiSoundId::ActionDenied));
    }

    // 5. Real install WAV verification for MAU-156 thruster & all Wave 10 UI cue IDs
    if (ctx.AssetRoot().has_value())
    {
        AudioEngine install;
        install.SetAssetRoot(*ctx.AssetRoot());
        SYN_REQUIRE(install.RegisteredWaveCount() > 1000u);

        const std::array<std::uint32_t, 12> wave10Ids{{
            install.ResolveMauModel156ThrusterSoundId(0u),
            install.ResolveMauModel156ThrusterSoundId(1u),
            install.ResolveMauModel156ThrusterSoundId(2u),
            install.ResolveOreInventoryCueSoundId(OreInventoryCueKind::SplitStack),
            install.ResolveOreInventoryCueSoundId(OreInventoryCueKind::ProcessStart),
            install.ResolveOreInventoryCueSoundId(OreInventoryCueKind::ProcessResult),
            install.ResolveCashShopBasketCueSoundId(CashShopBasketCueKind::AddItem),
            install.ResolveCashShopBasketCueSoundId(CashShopBasketCueKind::CheckoutSuccess),
            install.ResolveCashShopBasketCueSoundId(CashShopBasketCueKind::GiftSent),
            install.ResolveQbiCursorCueSoundId(QbiCursorCueKind::ShowPointer),
            install.ResolveQbiCursorCueSoundId(QbiCursorCueKind::ClickConfirm),
            install.ResolveQbiCursorCueSoundId(QbiCursorCueKind::StepMismatch),
        }};
        for (const std::uint32_t id : wave10Ids)
        {
            SYN_CHECK(install.ResolveAndCacheSample(id));
        }
    }
}
} // namespace synaptix::audio::tests
