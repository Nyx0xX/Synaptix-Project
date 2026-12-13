#pragma once
#include <stdint.h>

// =============================================================
// GLOBAL ADDRESS TABLE (RVA MAP)
// =============================================================
// Centralized definitions for all Legacy Game Engine offsets.
// Base Address is assumed to be retrieved via GetModuleHandle(NULL).

namespace RVA {
// ---------------------------------------------------------
// Player Logic (Hooks)
// ---------------------------------------------------------
constexpr uintptr_t CalcExp = 0x322D0;         // CPlayer::CalcExp
constexpr uintptr_t AlterExp = 0x345C0;        // CPlayer::AlterExp
constexpr uintptr_t SetServerRate = 0x18F480;  // CMainThread::SetServerRate
constexpr uintptr_t AlterExp_Animus = 0xDA790; // CAnimus::AlterExp
constexpr uintptr_t Emb_AlterStat =
    0x30DA0; // CPlayer::Emb_AlterStat (Central Mastery)

// [GLOBAL RATE VARIABLES]
// Bases for memory-direct overrides found via Xrefs
constexpr uintptr_t g_ItemRootRate = 0x835400;
constexpr uintptr_t g_MasteryRate = 0x83540C;
constexpr uintptr_t g_PlayerExpRate = 0x835414;
constexpr uintptr_t g_AnimsExpRate = 0x835410;
constexpr uintptr_t g_LostExpRate = 0x83541C;
constexpr uintptr_t g_ForceRate = 0x835408;
constexpr uintptr_t SetDamage = 0x36780; // Possible Update Required?
constexpr uintptr_t ChatAllRequest =
    0x15D4B0; // Verified via IDA (0x14015D4B0)yer::pc_ChatAllRequest
constexpr uintptr_t ChatCircleRequest =
    0x15C4F0;                                  // Verified via IDA (0x14015C4F0)
constexpr uintptr_t ChatMapRequest = 0x15D2C0; // Verified via IDA (0x14015D2C0)
constexpr uintptr_t ChatCheatRequest =
    0x15CD50; // Verified via IDA (0x14015CD50)
constexpr uintptr_t SendData_ChatTrans =
    0xA03B0; // Notice Interceptor (Verified by Nyx)
constexpr uintptr_t TakeGroundingItem =
    0x7D7E0; // CPlayer::pc_TakeGroundingItem
constexpr uintptr_t CreateItemBox =
    0x10F840; // CItemBox* CreateItemBox(_STORAGE_LIST::_db_con*, CPlayer*, ...)
              // FIRST overload — player drops only
constexpr uintptr_t CItemBoxCreate =
    0x10E670; // CItemBox::Create — catches ALL item box creation
constexpr uintptr_t GetEff_Have = 0x4CD60; // _effect_parameter::GetEff_Have
constexpr uintptr_t GetIndexEmptyCon =
    0xC7490;                                 // _STORAGE_LIST::GetIndexEmptyCon
constexpr uintptr_t IsRidingUnit = 0xC1BA0;  // CPlayer::IsRidingUnit
constexpr uintptr_t IsSiegeMode = 0xAECD0;   // CPlayer::IsSiegeMode
constexpr uintptr_t IsPartyMode = 0x1CA50;   // CPartyPlayer::IsPartyMode
constexpr uintptr_t IsBossMonster = 0x50850; // CMonster::IsBossMonster
constexpr uintptr_t TowerIsEmpty = 0x72390;  // _TOWER_PARAM::IsEmpty
constexpr uintptr_t Emb_AlterDurPoint = 0x303F0; // CPlayer::Emb_AlterDurPoint
constexpr uintptr_t Emb_AddStorage = 0x2F410;    // CPlayer::Emb_AddStorage
constexpr uintptr_t GetNewItemSerial = 0xC5C60;  // CPlayerDB::GetNewItemSerial
constexpr uintptr_t IsOverLapItem = 0x168F0;     // IsOverLapItem(int tableCode)
constexpr uintptr_t pc_CanSelectClassRequest =
    0x667D0; // CPlayer::pc_CanSelectClassRequest
constexpr uintptr_t pc_SelectClassRequest =
    0x64200; // CPlayer::pc_SelectClassRequest
constexpr uintptr_t SendMsg_SelectClassResult =
    0xA2280; // CPlayer::SendMsg_SelectClassResult
constexpr uintptr_t InsertSFContEffect =
    0x11A7B0; // CCharacter::InsertSFContEffect
constexpr uintptr_t RemoveSFContEffect =
    0x11B350;                                // CCharacter::RemoveSFContEffect
constexpr uintptr_t UpdateSFCont = 0x11B800; // CCharacter::UpdateSFCont
constexpr uintptr_t IsSFActableByClass = 0x70170; // CPlayer::IsSFActableByClass

// ---------------------------------------------------------
// Player Data Access (Getters/Setters)
// ---------------------------------------------------------
constexpr uintptr_t GetLevel = 0x48F00;  // CPlayer::GetLevel
constexpr uintptr_t GetHP = 0x48EA0;     // CPlayer::GetHP
constexpr uintptr_t GetFP = 0x4FAA0;     // CPlayer::GetFP
constexpr uintptr_t GetSP = 0x4FAE0;     // CPlayer::GetSP
constexpr uintptr_t GetDP = 0x4FB20;     // CPlayer::GetDefense (DP)
constexpr uintptr_t GetMaxFP = 0x4E520;  // CPlayer::GetMaxFP
constexpr uintptr_t GetMaxSP = 0x4E5A0;  // CPlayer::GetMaxSP
constexpr uintptr_t GetMaxDP = 0x4C9D0;  // CPlayer::GetMaxDP
constexpr uintptr_t IsPremium = 0x41010; // CPlayer::IsPremium

// ---------------------------------------------------------
// Stat Uncap Packet Senders
// ---------------------------------------------------------
constexpr uintptr_t SendMsg_MaxHFSP       = 0x99C80; // CPlayer::SendMsg_MaxHFSP [11,3]
constexpr uintptr_t SendMsg_Recover       = 0x99D40; // CPlayer::SendMsg_Recover [11,2]
constexpr uintptr_t SendMsg_AlterSPInform = 0xA2710; // CPlayer::SendMsg_AlterSPInform [11,12]
constexpr uintptr_t SendMsg_AlterHPInform = 0xA2830; // CPlayer::SendMsg_AlterHPInform [11,14]
constexpr uintptr_t SendMsg_AlterMaxDP    = 0xA2C10; // CPlayer::SendMsg_AlterMaxDP [11,133]
constexpr uintptr_t SendMsg_SetHPInform   = 0xA3BF0; // CPlayer::SendMsg_SetHPInform [17,13]
constexpr uintptr_t SendMsg_SetSPInform   = 0xA3C90; // CPlayer::SendMsg_SetSPInform [17,14]

// ---------------------------------------------------------
// Combat Attack Serializers & Broadcast (ZoneServer x64)
// ---------------------------------------------------------
constexpr uintptr_t SendMsg_AttackResult_Gen             = 0x97A60; // [5, 7] Normal Attack
constexpr uintptr_t SendMsg_AttackResult_Skill           = 0x97C80; // [5, 8] Skill Attack
constexpr uintptr_t SendMsg_AttackResult_Force           = 0x97F20; // [5, 9] Force Attack
constexpr uintptr_t SendMsg_AttackResult_SelfDestruction = 0x98570; // [5, 25] Self-Destruct
constexpr uintptr_t CircleReport                         = 0x120C50; // CGameObject::CircleReport (5-arg)
constexpr uintptr_t CircleReport_5Arg                    = 0x120C50; // CGameObject::CircleReport(uchar*, char*, int, bool)
constexpr uintptr_t CircleReport_6Arg                    = 0x120F90; // CGameObject::CircleReport(uchar*, char*, int, uint32_t, bool)

constexpr uintptr_t GetDalant = 0xF710; // CPlayerDB::GetDalant
constexpr uintptr_t GetGold   = 0xF720; // CPlayerDB::GetGold
constexpr uintptr_t SetDalant =
    0x4F9E0; // CPlayerDB::SetDalant (or CPlayer::SetMoney)
constexpr uintptr_t IsClassChangeableLv =
    0xC5A30; // CPlayerDB::IsClassChangeableLv

// ---------------------------------------------------------
// Animus Logic
// ---------------------------------------------------------
constexpr uintptr_t GetAnimusLevel = 0xDE440; // CAnimus::GetLevel

// ---------------------------------------------------------
// Objects / Global Arrays
// ---------------------------------------------------------
constexpr uintptr_t ItemBoxBase = 0xEA4130; // g_ItemBox array pointer

// ---------------------------------------------------------
// GM Commands (Native Table Integration)
// ---------------------------------------------------------
constexpr uintptr_t RegistCheatTable = 0x19F950;
constexpr uintptr_t RegistCheatTableUnion = 0x19F9D0;
constexpr uintptr_t RegistCheatTableOnlyInternal = 0x1A2C60;
constexpr uintptr_t RegistCheat = 0x1A3530;
constexpr uintptr_t RegistCheatEndRecord = 0x1A3AC0;

// ---------------------------------------------------------
// Static Patches (Offsets from Base)
// ---------------------------------------------------------
constexpr uintptr_t BankGoldMax = 0x5E4330;   // 0x1405E4330 - 0x140000000
constexpr uintptr_t BankDalantMax = 0x5E4338; // 0x1405E4338 - 0x140000000
constexpr uintptr_t TrunkIoMoneyRequest =
    0xB7BB0; // 0x1400B7BB0 (Trunk Deposit/Withdraw clamp)
constexpr uintptr_t CanAddMoneyForMaxLimMoney = 0x19BA0; // 0x140019BA0
constexpr uintptr_t CanAddMoneyForMaxLimGold = 0x19C20;  // 0x140019C20
constexpr uintptr_t DataValidCheckRevise =
    0xD0A30;                              // 0x1400D0A30 (2B Loader Clamp)
constexpr uintptr_t AddDalant = 0x2D140;  // 0x14002D140 (2B Add Clamp)
constexpr uintptr_t dev_dalant = 0x84D30; // 0x140084D30 (2B GM Clamp)
constexpr uintptr_t AddGold = 0x2D370;    // 0x14002D370 (500k Gold Add Clamp)
constexpr uintptr_t dev_gold = 0x84E60;   // 0x140084E60 (500k GM Clamp)
constexpr uintptr_t Reged_Char_Complete =
    0xC9A70; // 0x1400C9A70 (Lobby UI Clamp)

// ---------------------------------------------------------
// Networking & Global Processes
// ---------------------------------------------------------
constexpr uintptr_t LoadSendMsg_Raw = 0x3CACB0;
constexpr uintptr_t LoadSendMsg_Wrapper = 0x3CB2E0;
constexpr uintptr_t g_NetProcess = 0xEA4018; // Corrected: g_Network.m_pProcess[0] in ZoneServer x64 (verified from disassembly)
constexpr uintptr_t g_Main = 0xEF3370;       // CMainThread Global RVA
// ZoneServer 4.15: native GetBoosterAddSpeed uses item table 7 (+0x4D0)
// and SFContDelMessage resolves effect table 0 at RVA 0x397E0380.
constexpr uintptr_t ItemRecordTables = 0x397DEA10;
constexpr uintptr_t EffectRecordTables = 0x397E0380;
constexpr uintptr_t RecordDataStride = 0xB0;
constexpr uintptr_t g_Player = 0x397EB280;   // CPlayer Array (.data)
constexpr uintptr_t ClientLineAnalysis = 0x16EE90; // CNetworkEX::ClientLineAnalysis (Main-17 Dispatcher)
constexpr uintptr_t pc_EquipPart = 0x77F80;
constexpr uintptr_t pc_EmbellishPart = 0x78440;
constexpr uintptr_t pc_OffPart = 0x78AF0;
constexpr uintptr_t pc_AlterItemSlotRequest = 0xB9780;
constexpr uintptr_t pc_AlterLinkBoardSlotRequest = 0xB98A0; // CPlayer::pc_AlterLinkBoardSlotRequest
constexpr uintptr_t Emb_EquipLink = 0x31DC0;                // CPlayer::Emb_EquipLink
constexpr uintptr_t SendMsg_LinkBoardDownloadResult = 0x9DAC0; // CPlayer::SendMsg_LinkBoardDownloadResult
constexpr uintptr_t CPlayerDB_PushLink = 0xC5390;           // CPlayerDB::PushLink
constexpr uintptr_t CPlayerDB_PopLink = 0xC5460;            // CPlayerDB::PopLink
constexpr uintptr_t CPlayerDB_GetPtrItemStorage = 0xC5CC0;  // CPlayerDB::GetPtrItemStorage
constexpr uintptr_t CUserDB_Update_LinkBoardSlot = 0xCDC30; // CUserDB::Update_LinkBoardSlot
constexpr uintptr_t SendMsg_EquipPartResult = 0x9B5D0;  // [7,10]
constexpr uintptr_t SendMsg_EmbellishResult = 0x9B660;  // [7,12]
constexpr uintptr_t SendMsg_OffPartResult = 0x9B6F0; // [7,14]; 0x9B700 is inside this function
constexpr uintptr_t NetClose = 0x241E0;              // CPlayer::NetClose
constexpr uintptr_t ExitUpdateDataToWorld = 0x31EF0; // CPlayer::ExitUpdateDataToWorld
constexpr uintptr_t SetEquipEffect = 0x27FD0;        // CPlayer::SetEquipEffect
constexpr uintptr_t CalcEquipSpeed = 0x2E860;        // CPlayer::CalcEquipSpeed
constexpr uintptr_t IsEffectableEquip = 0x2EEF0;     // CPlayer::IsEffectableEquip
constexpr uintptr_t SenseState = 0x2EE30;            // CPlayer::SenseState
constexpr uintptr_t GetSkillLv = 0x0F7F0;            // _MASTERY_PARAM::GetSkillLv
constexpr uintptr_t EquipSF_IsEnableSkill = 0xD5EF0; // CEquipItemSFAgent::IsEnableSkill
constexpr uintptr_t EquipSF_StartContSF = 0xD6200;   // CEquipItemSFAgent::StartContSF
constexpr uintptr_t EquipSF_EndContSF = 0xD6350;     // CEquipItemSFAgent::EndContSF
constexpr uintptr_t BreakCloakBooster = 0x3D8A0;     // CPlayer::BreakCloakBooster

// ---------------------------------------------------------
// 13-Slot Buff Engine RVAs
// ---------------------------------------------------------
constexpr uintptr_t db_Load_UI = 0x145FE0;   // CMainThread::_db_Load_UI
constexpr uintptr_t db_Update_UI = 0x14B520; // CMainThread::_db_Update_UI
constexpr uintptr_t SFContInsertMessage =
    0x2B360;                                    // CPlayer::SFContInsertMessage
constexpr uintptr_t SFContDelMessage = 0x2B5A0; // CPlayer::SFContDelMessage
constexpr uintptr_t SFContUpdateTimeMessage =
    0x2B750; // CPlayer::SFContUpdateTimeMessage
constexpr uintptr_t SendMsg_AddEffect = 0xA4410; // CPlayer::SendMsg_AddEffect
constexpr uintptr_t SendMsg_AlterContEffectTime =
    0xA4180; // CPlayer::SendMsg_AlterContEffectTime
constexpr uintptr_t LoadSendMsg = 0x3CA0B0;  // WARNING: Inside CNetProcess::RecvThread (DO NOT USE); use LoadSendMsg_Raw / LoadSendMsg_Wrapper
constexpr uintptr_t GetRecord = 0xF5F0;      // CRecordData::GetRecord (Effect)
constexpr uintptr_t CalcEffectBit = 0x4F2C0; // CCharacter::CalcEffectBit
constexpr uintptr_t GetSFContCurTime =
    0xF730;                                 // _sf_continous::GetSFContCurTime
constexpr uintptr_t SetEff_Plus = 0x4E8E0;  // _effect_parameter::SetEff_Plus
constexpr uintptr_t SetEff_Rate = 0x4E840;  // _effect_parameter::SetEff_Rate
constexpr uintptr_t SetEff_State = 0x4E990; // _effect_parameter::SetEff_State
constexpr uintptr_t RemoveSFContHelpByEffect =
    0x11B5F0; // CCharacter::RemoveSFContHelpByEffect

// ---------------------------------------------------------
// Optimization & System
// ---------------------------------------------------------
constexpr uintptr_t OnDQSRun = 0x183330;
constexpr uintptr_t PopNode_Front = 0x48440;
constexpr uintptr_t AsyncLogger_LogInternal = 0x316240;
constexpr uintptr_t CLogFile_Write = 0x49540;
constexpr uintptr_t OnLoop = 0x3C98D0;
constexpr uintptr_t DatabaseInit = 0x181B90;

// ---------------------------------------------------------
// ZoneEngine Native Acceleration RVAs (x64)
// ---------------------------------------------------------
constexpr uintptr_t ContUserSaveJobCheck      = 0x18E6B0; // CMainThread::ContUserSaveJobCheck
constexpr uintptr_t UpdateContUserSave        = 0x0CBE80; // CUserDB::UpdateContUserSave(bool bDirect)
constexpr uintptr_t CMapData_UpdateSecterList = 0x128A00; // CMapData::UpdateSecterList
constexpr uintptr_t CMapData_EnterMap         = 0x128B50; // CMapData::EnterMap
constexpr uintptr_t CMapData_ExitMap          = 0x128CE0; // CMapData::ExitMap
constexpr uintptr_t CMapData_GetSectorListPlayer = 0x1286F0; // CMapData::GetSectorListPlayer
constexpr uintptr_t SendThread                = 0x3CA8F0; // CNetProcess::SendThread
constexpr uintptr_t SendLoop                  = 0x3CAA80; // CNetProcess::_SendLoop
constexpr uintptr_t NetFrameRate_CalcFrameRate = 0x3CDCE0; // CNetFrameRate::CalcFrameRate
constexpr uintptr_t CLevel_GetNextYposForServer    = 0x425D70; // CLevel::GetNextYposForServer
constexpr uintptr_t CLevel_GetNextYposForServerFar = 0x426920; // CLevel::GetNextYposForServerFar

constexpr uintptr_t Patch_PassiveSpecialization = 0x639EB;
constexpr uintptr_t Patch_SkillTierLimit = 0x6F310;
constexpr uintptr_t nMPL = 0x833658;
constexpr uintptr_t nSpMPL = 0x833668;

constexpr uintptr_t pc_ForceRequest_MasteryJump =
    0x67ECF; // JNZ after IsSFUsableSFMastery
constexpr uintptr_t skill_process_MasteryJump =
    0x6A07C; // JNZ after IsSFUsableSFMastery

// --- Cooldown Decoupler RVAs ---
constexpr uintptr_t IsDelay = 0x5EE70;  // _ATTACK_DELAY_CHECKER::IsDelay
constexpr uintptr_t SetDelay = 0x5EA80; // _ATTACK_DELAY_CHECKER::SetDelay

// --- Dynamic Decoupler Offsets ---
constexpr uintptr_t g_Main_Table_Offset = 0x30340;
constexpr uintptr_t FLD_Lv_Offset = 0x150;

// ---------------------------------------------------------
// War Simulation Bots RVAs (Verified x64)
// ---------------------------------------------------------
constexpr uintptr_t MainThread_OnRun    = 0x1897E0; // CMainThread::OnRun
constexpr uintptr_t OtherShapeRequest   = 0x1605D0; // CNetworkEX::OtherShapeRequest
constexpr uintptr_t ProcessCheatCommand = 0x20DB80; // ProcessCheatCommand(CPlayer*, char*)
constexpr uintptr_t pc_AllUserMsgInform = 0x18A940; // CMainThread::pc_AllUserMsgInform
constexpr uintptr_t g_MapOper           = 0xE09EB0; // CMapOperation g_MapOper
constexpr uintptr_t MapOper_GetMapIdx   = 0x1381E0; // CMapOperation::GetMap(CMapData*)
constexpr uintptr_t MapData_IsMapIn     = 0x128960; // CMapData::IsMapIn(float* fPos)
} // namespace RVA

// Byte/Size Constants
namespace Const {
constexpr uintptr_t ExeSize = 0x4000000; // 64MB Range Check
}

// Struct Offsets (Member Variables)
namespace Offset {
constexpr uintptr_t GMFlag = 0x751;     // CPlayer::m_bOper
constexpr uintptr_t UserGrade = 0x754;  // CPlayer::m_byUserDgr
constexpr uintptr_t AnimusPtr = 0xBE08; // CPlayer::m_pRecalledAnimusChar
} // namespace Offset
