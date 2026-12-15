#include "nativefix/WarRenderOptimizer.h"
#include "hooks/D3D.h"
#include "nativefix/WarFrameGovernor.h"
#include "nativefix/SynaptixThreadPool.h"
#include "nativefix/RfsAsyncCache.h"
#include "renderer/D3D9Bridge.h"
#include "core/SafeRead.h"
#include "core/ThreadOptimizer.h"
#include "MinHook.h"

#include <windows.h>
#include <emmintrin.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <mutex>
#include <string>
#include <vector>

namespace NativeFix {
namespace WarRenderOptimizer {
namespace {

// Verified RF_Online 4.15 RVAs (VA - 0x00400000 from RF_Online_415.bin.c)
constexpr uintptr_t kRvaLocalPlayerPtr          = 0x23BB9A0; // dword_27BB9A0
constexpr uintptr_t kRvaTargetMgrPtr            = 0xBEF1D8;  // dword_FEF1D8
constexpr uintptr_t kRvaIsSelectedTarget        = 0x1247C0;  // sub_5247C0: BOOL __thiscall(int*, _DWORD*)
constexpr uintptr_t kRvaUpdateActorVisual       = 0x114BD0;  // sub_514BD0: int __thiscall(void*, char*)
constexpr uintptr_t kRvaRenderActor             = 0x114FB0;  // sub_514FB0: void __thiscall(void*, float*)
constexpr uintptr_t kRvaDrawPlayerNameplateEntry = 0x04F2D0; // sub_44F2D0: int __thiscall(char*)
constexpr uintptr_t kRvaDrawParticleEmitter     = 0x4CEE60;  // sub_8CEE60: int __cdecl(int, int, float*, unsigned int)
constexpr uintptr_t kRvaAzirangRefraction       = 0x4B6600;  // sub_8B6600: int __cdecl(int a1)
constexpr uintptr_t kRvaRenderShadows           = 0x370D10;  // sub_770D10: int __cdecl(int a1)
constexpr uintptr_t kRvaGetDynLightCount        = 0x49CC80;  // sub_89CC80: int __cdecl()
constexpr uintptr_t kRvaDrawPlayerNameplate     = 0x2506A0;  // sub_6506A0: int __cdecl(...)
constexpr uintptr_t kRvaFontDraw                = 0x4F1440;  // sub_8F1440: int __thiscall(void*, float*, int, char*, int, float)
constexpr uintptr_t kRvaSpineTransform          = 0x364430;  // sub_764430: int __cdecl(void*)
constexpr uintptr_t kRvaRenderSkillEffectSlot   = 0x36C450;  // sub_76C450: __usercall(int*@<edi>, int)
constexpr uintptr_t kRvaActorHitLight           = 0x36DBB0;  // sub_76DBB0: void __cdecl(float*)
constexpr uintptr_t kRvaUploadSubmeshBones      = 0x505650;  // sub_905650: int __thiscall(_DWORD*, int, int, int, int)
constexpr uintptr_t kRvaEvalModelBones          = 0x50BF70;  // sub_90BF70: void __thiscall(float*, int)
constexpr uintptr_t kRvaBoneInitFlags           = 0x2545340; // dword_2945340
constexpr uintptr_t kRvaSkillEffectPosAlt       = 0x24A0634; // unk_28A0634 (stride 136, m[12..14] world XYZ)
constexpr uintptr_t kRvaSkillEffectFlags        = 0x24A065C; // dword_28A065C (stride 136)

// Pure SSE2 native math replacements (identical ABI/semantics, zero D3DX/x87 overhead)
constexpr uintptr_t kRvaMatMulD3DX              = 0x51D160;  // sub_91D160: float* __cdecl(float*, const float*, const float*)
constexpr uintptr_t kRvaMatMulR3                = 0x4A8370;  // sub_8A8370: float* __cdecl(float*, const float*, const float*)
constexpr uintptr_t kRvaTransformProjR3         = 0x4A8DB0;  // sub_8A8DB0: int __cdecl(float*, const float*, const float*, const float*)
constexpr uintptr_t kRvaTransformAffineR3       = 0x4A8EF0;  // sub_8A8EF0: float* __cdecl(float*, const float*, const float*)
constexpr uintptr_t kRvaViewportScaleX          = 0x2512FD0; // flt_2912FD0
constexpr uintptr_t kRvaViewportScaleY          = 0x2512FD4; // flt_2912FD4
constexpr uintptr_t kRvaViewportOffX            = 0x2512FD8; // flt_2912FD8
constexpr uintptr_t kRvaViewportOffY            = 0x2512FE0; // flt_2912FE0

// Clean-ABI capture-only phase profiling hooks
constexpr uintptr_t kRvaProfBegin               = 0x4C9E40;  // sub_8C9E40: void __thiscall(void*)
constexpr uintptr_t kRvaProfEnd                 = 0x4C9FC0;  // sub_8C9FC0: unsigned int __thiscall(void*)
constexpr uintptr_t kRvaProfMark                = 0x4CA130;  // sub_8CA130: void __thiscall(void*, const char*)
constexpr uintptr_t kRvaNetUpdate               = 0x1532E0;  // sub_5532E0: void* __thiscall(void*)
constexpr uintptr_t kRvaActorMove               = 0x111BD0;  // sub_511BD0: int __thiscall(void*)
constexpr uintptr_t kRvaActorVis                = 0x1139D0;  // sub_5139D0: int __thiscall(void*)
constexpr uintptr_t kRvaActorAnim               = 0x1146E0;  // sub_5146E0: int __thiscall(void*)
constexpr uintptr_t kRvaEffectUpdate            = 0x37D3C0;  // sub_77D3C0: void __cdecl()
constexpr uintptr_t kRvaActorDraw               = 0x114E30;  // sub_514E30: int __thiscall(void*)
constexpr uintptr_t kRvaDeferredOpaque          = 0x518DB0;  // sub_918DB0: int __thiscall(void*, void*)
constexpr uintptr_t kRvaDeferredAlpha           = 0x518E40;  // sub_918E40: void __fastcall(uint32_t, uint32_t, int)
constexpr uintptr_t kRvaPlates1                 = 0x115200;  // sub_515200: int __thiscall(void*)
constexpr uintptr_t kRvaPlates2                 = 0x1156C0;  // sub_5156C0: int __thiscall(void*)

// Static marker string RVAs passed to sub_8CA130 in sub_53C1E0
constexpr uintptr_t kRvaMarkMapStart            = 0x6A1414;  // byte_AA1414
constexpr uintptr_t kRvaMarkMapEnd              = 0x6A1404;  // byte_AA1404
constexpr uintptr_t kRvaMarkEff1Start           = 0x6A13C8;  // byte_AA13C8
constexpr uintptr_t kRvaMarkEff1End             = 0x6A13B0;  // byte_AA13B0

// Run 13 Material pipeline RVAs
constexpr uintptr_t kRvaResetModelMat           = 0x5077E0;  // sub_9077E0: void __thiscall(void*, int)
constexpr uintptr_t kRvaApplySubmeshMat         = 0x50F560;  // sub_90F560: void __stdcall(int, int, int, int)
constexpr uintptr_t kRvaHasEquipGlow            = 0x510030;  // sub_910030: uint8_t __cdecl(int, uint32_t, uint32_t, int)
constexpr uintptr_t kRvaApplyMatByName          = 0x511880;  // sub_911880: int __cdecl(int, int, const char*, int)
constexpr uintptr_t kRvaApplyEquipMat911D80     = 0x511D80;  // sub_911D80: int* __thiscall(void*, int, int, int)
constexpr uintptr_t kRvaApplyEquipMat9122A0     = 0x5122A0;  // sub_9122A0: void __cdecl(int, int, uint32_t, uint32_t, int)

// Run 13 Bone link / spine lookup / bone copy / actor anim RVAs
constexpr uintptr_t kRvaLinkModelBones          = 0x523F60;  // sub_923F60: int __cdecl(const char*, int, int, int)
constexpr uintptr_t kRvaSetBoneOverrideMat      = 0x519EC0;  // sub_919EC0: int __stdcall(const char*, int, Mat4ByVal) [ret 0x48]
constexpr uintptr_t kRvaPlayerBoneCopy          = 0x0422E0;  // sub_4422E0: int __thiscall(void**, int, int, int)
constexpr uintptr_t kRvaPlayerProcAnim          = 0x0546F0;  // sub_4546F0: void __thiscall(void*)
constexpr uintptr_t kRvaPlayerPreAnim           = 0x054800;  // sub_454800: float* __thiscall(void*)

// Run 13 Direct D3DX IAT thunks (6-byte FF 25 jmp thunks)
constexpr uintptr_t kRvaD3DXMatMulThunk         = 0x3F3116;  // 0x7F3116: float* __stdcall(float*, const float*, const float*)
constexpr uintptr_t kRvaD3DXVec3TransThunk      = 0x3F3122;  // 0x7F3122: float* __stdcall(float*, const float*, const float*)

// Run 13 Capture-only sub-phase timers
constexpr uintptr_t kRvaMeshDraw918280          = 0x518280;  // sub_918280: void __thiscall(void*, void*, float*, float, float, int, int)
constexpr uintptr_t kRvaGlowQueuePush           = 0x11CB70;  // sub_51CB70: void __thiscall(void*, void*)
constexpr uintptr_t kRvaGlowQueueClear          = 0x11CD90;  // sub_51CD90: int* __thiscall(void*)
constexpr uintptr_t kRvaEffSlotUpdate           = 0x36B0C0;  // sub_76B0C0: uint32_t __cdecl()
constexpr uintptr_t kRvaEffProjUpdate           = 0x386EC0;  // sub_786EC0: int __cdecl()
constexpr uintptr_t kRvaTargetUiRender          = 0x123470;  // sub_523470: void __thiscall(void*)

// Run 14 511-player O(N^2) / heap-churn / raycast / pass-2 / nameplate RVAs
constexpr uintptr_t kRvaCharMgrPtr              = 0x23BB998; // dword_27BB998
constexpr uintptr_t kRvaMagicEffArr             = 0x24B22C0; // dword_28B22C0
constexpr uintptr_t kRvaMagicEffCount           = 0x24B21D8; // dword_28B21D8
constexpr uintptr_t kRvaGetActorEffMgr          = 0x013D30;  // sub_413D30: int* __thiscall(void*)
constexpr uintptr_t kRvaStopMagicEff            = 0x36AD70;  // sub_76AD70: int __cdecl(int, float)
constexpr uintptr_t kRvaClearActorEff           = 0x3702C0;  // sub_7702C0: int __cdecl(int*)
constexpr uintptr_t kRvaFindActor512FC0         = 0x112FC0;  // sub_512FC0: void* __thiscall(int*, uint32_t, int)
constexpr uintptr_t kRvaCleanMagicEff7704E0     = 0x3704E0;  // sub_7704E0: uint32_t __cdecl()
constexpr uintptr_t kRvaShouldSkipVisualEffect77A200 = 0x37A200; // sub_77A200: int __thiscall(void**)
constexpr uintptr_t kRvaActorVisCheck75F490     = 0x35F490;  // sub_75F490: int __thiscall(char*)
constexpr uintptr_t kRvaActorLosCheck442BF0     = 0x042BF0;  // sub_442BF0: uint32_t __thiscall(void*)
constexpr uintptr_t kRvaRayLos5C3370            = 0x1C3370;  // sub_5C3370: int __cdecl(char*)

// Run 15 Strangler Fig Phase 1 RVAs
constexpr uintptr_t kRvaDispatchEffectEvent782070 = 0x382070; // sub_782070: void __thiscall(void*, uint32_t*)
constexpr uintptr_t kRvaActorVisStep513B50        = 0x113B50; // sub_513B50: int __thiscall(int*, char, void**)
constexpr uintptr_t kRvaPlates1Actor515410        = 0x115410; // sub_515410: void __thiscall(void*, char*)
constexpr uintptr_t kRvaPlates2Actor5157D0        = 0x1157D0; // sub_5157D0: void __thiscall(void*, void*)
constexpr uintptr_t kRvaAnimNeedFull440130        = 0x040130; // sub_440130: int __thiscall(float*, int)
constexpr uintptr_t kRvaAdvanceAnimClock75EE60    = 0x35EE60; // sub_75EE60: float* __thiscall(float*, int)
constexpr uintptr_t kRvaShouldSkipTargetEffect77A260 = 0x37A260; // sub_77A260: int __thiscall(void**)
constexpr uintptr_t kRvaShouldRenderPart454450    = 0x054450; // sub_454450: BOOL __thiscall(void*, uint8_t)

// Single-Core War Breakaway, Camera/Frustum, Audio, Net Poll, Archive & Teardown RVAs
constexpr uintptr_t kRvaCamInvView               = 0x2513C18; // 0x02913C18: float[16] inverse view
constexpr uintptr_t kRvaFrustumPlanes            = 0x2513CEC; // 0x02913CEC: float[6][4] outward frustum planes
constexpr uintptr_t kRvaNetMgrPtr                = 0x23BB994; // dword_27BB994
constexpr uintptr_t kRvaNetPumpWinMain           = 0x4928A0;  // sub_8928A0: int __thiscall(void*)
constexpr uintptr_t kRvaPlaySound                = 0x4A5610;  // sub_8A5610: void __cdecl(_DWORD*, int, float, int, float*)
constexpr uintptr_t kRvaMapTeardown              = 0x4CFC40;  // sub_8CFC40: void __thiscall(void*)
constexpr uintptr_t kRvaFreeAniRecord            = 0x51AA90;  // sub_91AA90: void __thiscall(void*)
constexpr uintptr_t kRvaResLookupLower           = 0x51AF30;  // sub_91AF30: char* __thiscall(void*, char*)
constexpr uintptr_t kRvaResRegister              = 0x51B680;  // sub_91B680: char __thiscall(void*, char*)
constexpr uintptr_t kRvaBoneNameLookup           = 0x508F50;  // sub_908F50: int __thiscall(void*, const char*)
constexpr uintptr_t kRvaRpkOpen                  = 0x4CF9C0;  // sub_8CF9C0: FILE* __thiscall(void*, char*, char*)
constexpr uintptr_t kRvaRpkExists                = 0x4CFA20;  // sub_8CFA20: int __thiscall(void*, char*)
constexpr uintptr_t kRvaRpkSize                  = 0x4CFA80;  // sub_8CFA80: int __thiscall(void*, char*)
constexpr uintptr_t kRvaRpkOpenSingle            = 0x4CF5E0;  // sub_8CF5E0: FILE* __thiscall(void*, uint8_t*, char*)
constexpr uintptr_t kRvaRfsRead                  = 0x51EBC0;  // sub_91EBC0: void* __cdecl(char*)
constexpr uintptr_t kRvaRfsStrInit               = 0x00D3A0;  // sub_40D3A0
constexpr uintptr_t kRvaRfsMapFind               = 0x51E790;  // sub_91E790
constexpr uintptr_t kRvaRfsMapBuckets            = 0x2775808; // byte_2B75808
constexpr uintptr_t kRvaRfsMapEndNodes           = 0x277580C; // dword_2B7580C
constexpr uintptr_t kRvaRfFree                   = 0x415521;  // j__free
constexpr uintptr_t kRvaDdsXor1                  = 0x51BBB0;  // sub_91BBB0: void* __thiscall(char*)
constexpr uintptr_t kRvaDdsXorKey1               = 0x7D52D8;  // dword_BD52D8
constexpr uintptr_t kRvaDdsXor2                  = 0x4D9D20;  // sub_8D9D20: void* __thiscall(char*)
constexpr uintptr_t kRvaDdsXorKey2               = 0x7D4DE8;  // dword_BD4DE8
constexpr uintptr_t kRvaRotMatConst              = 0x7D5208;  // unk_BD5208 (RF mesh axis basis)

struct Mat4ByVal {
    uint32_t d[16];
};
static_assert(sizeof(Mat4ByVal) == 64, "Mat4ByVal must match 64-byte stack argument");

// RF_Online world units: sub_770D10 uses 230 units (~23m) for character shadow range.
constexpr float kDistSq14m = 140.0f * 140.0f;
constexpr float kDistSq16m = 160.0f * 160.0f;
constexpr float kDistSq20m = 200.0f * 200.0f;
constexpr float kDistSq22m = 220.0f * 220.0f;
constexpr float kDistSq24m = 240.0f * 240.0f;
constexpr float kDistSq28m = 280.0f * 280.0f;
constexpr float kDistSq32m = 320.0f * 320.0f;
constexpr float kDistSq35m = 350.0f * 350.0f;
constexpr float kDistSq36m = 360.0f * 360.0f;
constexpr float kDistSq40m = 400.0f * 400.0f;
constexpr float kDistSq65m = 650.0f * 650.0f;
constexpr float kDistSq70m = 700.0f * 700.0f;
constexpr float kDistSq75m = 750.0f * 750.0f;
constexpr float kDistSq80m = 800.0f * 800.0f;
constexpr float kDistSq85m = 850.0f * 850.0f;

using t_IsSelectedTarget = BOOL(__thiscall*)(void* targetMgr, const void* actor);
using t_UpdateActorVisual = int(__thiscall*)(void* self, char* actor);
using t_RenderActor = void(__thiscall*)(void* self, float* actor);
using t_DrawPlayerNameplateEntry = int(__thiscall*)(char* self);
using t_DrawParticleEmitter = int(__cdecl*)(int emitter, int a2, float* matrix4x4, unsigned int a4);
using t_AzirangRefraction = int(__cdecl*)(int emitter);
using t_RenderShadows = int(__cdecl*)(int detail);
using t_GetDynLightCount = int(__cdecl*)();
using t_DrawPlayerNameplate = int(__cdecl*)(float* screenPos, char* name, int nameColor,
                                            char* title, int titleColor, unsigned int* guildEmblem,
                                            int* guildColors, char* prefix, int rankRace);
using t_FontDraw = int(__thiscall*)(void* self, float* pos, int color, char* text, int flags, float scale);
using t_SpineTransform = int(__cdecl*)(void* actor);
using t_ActorHitLight = void(__cdecl*)(float* actor);
using t_UploadSubmeshBones = int(__thiscall*)(uint32_t* self, int a2, int a3, int a4, int a5);
using t_EvalModelBones = void(__thiscall*)(float* self, int modelA2);
using t_MatMulD3DX = float*(__cdecl*)(float* out, const float* a, const float* b);
using t_MatMulR3 = float*(__cdecl*)(float* out, const float* a2, const float* a3);
using t_TransformProjR3 = int(__cdecl*)(float* out4, const float* m, const float* v, const float* off3);
using t_TransformAffineR3 = float*(__cdecl*)(float* out3, const float* v, const float* m);
using t_ProfBegin = void(__thiscall*)(void* self);
using t_ProfEnd = unsigned int(__thiscall*)(void* self);
using t_ProfMark = void(__thiscall*)(void* self, const char* label);
using t_NetUpdate = void*(__thiscall*)(void* self);
using t_ThiscallInt0 = int(__thiscall*)(void* self);
using t_EffectUpdate = void(__cdecl*)();
using t_DeferredOpaque = int(__thiscall*)(void* self, void* a2);
using t_DeferredAlpha = void(__fastcall*)(uint32_t a1, uint32_t a2, int a3);
using t_SetVsConstF = int(__stdcall*)(uintptr_t, int, const float*, int);

t_UpdateActorVisual oUpdateActorVisual = nullptr;
t_RenderActor oRenderActor = nullptr;
t_DrawPlayerNameplateEntry oDrawPlayerNameplateEntry = nullptr;
t_DrawParticleEmitter oDrawParticleEmitter = nullptr;
t_AzirangRefraction oAzirangRefraction = nullptr;
t_RenderShadows oRenderShadows = nullptr;
t_GetDynLightCount oGetDynLightCount = nullptr;
t_DrawPlayerNameplate oDrawPlayerNameplate = nullptr;
t_FontDraw oFontDraw = nullptr;
t_SpineTransform oSpineTransform = nullptr;
void* oRenderSkillEffectSlot = nullptr;
t_ActorHitLight oActorHitLight = nullptr;
t_UploadSubmeshBones oUploadSubmeshBones = nullptr;
t_EvalModelBones oEvalModelBones = nullptr;
t_MatMulD3DX oMatMulD3DX = nullptr;
t_MatMulR3 oMatMulR3 = nullptr;
t_TransformProjR3 oTransformProjR3 = nullptr;
t_TransformAffineR3 oTransformAffineR3 = nullptr;
t_ProfBegin oProfBegin = nullptr;
t_ProfEnd oProfEnd = nullptr;
t_ProfMark oProfMark = nullptr;
t_NetUpdate oNetUpdate = nullptr;
t_ThiscallInt0 oActorMove = nullptr;
t_ThiscallInt0 oActorVis = nullptr;
t_ThiscallInt0 oActorAnim = nullptr;
t_EffectUpdate oEffectUpdate = nullptr;
t_ThiscallInt0 oActorDraw = nullptr;
t_DeferredOpaque oDeferredOpaque = nullptr;
t_DeferredAlpha oDeferredAlpha = nullptr;
t_ThiscallInt0 oPlates1 = nullptr;
t_ThiscallInt0 oPlates2 = nullptr;

using t_ResetModelMat = void(__thiscall*)(void*, int);
using t_ApplySubmeshMat = void(__stdcall*)(int, int, int, int);
using t_HasEquipGlow = uint8_t(__cdecl*)(int, uint32_t, uint32_t, int);
using t_ApplyMatByName = int(__cdecl*)(int, int, const char*, int);
using t_ApplyEquipMat911D80 = int*(__thiscall*)(void*, int, int, int);
using t_ApplyEquipMat9122A0 = void(__cdecl*)(int, int, uint32_t, uint32_t, int);
using t_LinkModelBones = int(__cdecl*)(const char*, int, int, int);
using t_SetBoneOverrideMat = int(__stdcall*)(const char*, int, Mat4ByVal);
using t_PlayerBoneCopy = int(__thiscall*)(void**, int, int, int);
using t_PlayerProcAnim = void(__thiscall*)(void*);
using t_PlayerPreAnim = float*(__thiscall*)(void*);
using t_D3DXMatMulThunk = float*(__stdcall*)(float*, const float*, const float*);
using t_D3DXVec3TransThunk = float*(__stdcall*)(float*, const float*, const float*);
using t_MeshDraw918280 = void(__thiscall*)(void*, void*, float*, float, float, int, int);
using t_GlowQueuePush = void(__thiscall*)(void*, void*);
using t_GlowQueueClear = int*(__thiscall*)(void*);
using t_EffSlotUpdate = uint32_t(__cdecl*)();
using t_EffProjUpdate = int(__cdecl*)();
using t_TargetUiRender = void(__thiscall*)(void*);
using t_GetActorEffMgr = int*(__thiscall*)(void*);
using t_StopMagicEff = int(__cdecl*)(int, float);
using t_ClearActorEff = int(__cdecl*)(int*);
using t_FindActor512FC0 = void*(__thiscall*)(int*, uint32_t, int);
using t_CleanMagicEff7704E0 = uint32_t(__cdecl*)();
using t_ShouldSkipVisualEffect77A200 = int(__thiscall*)(void**);
using t_ActorVisCheck75F490 = int(__thiscall*)(char*);
using t_ActorLosCheck442BF0 = uint32_t(__thiscall*)(void*);
using t_RayLos5C3370 = int(__cdecl*)(char*);
using t_DispatchEffectEvent782070 = void(__thiscall*)(void*, uint32_t*);
using t_ActorVisStep513B50 = int(__thiscall*)(int*, char, void**);
using t_Plates1Actor515410 = void(__thiscall*)(void*, char*);
using t_Plates2Actor5157D0 = void(__thiscall*)(void*, void*);
using t_AnimNeedFull440130 = int(__thiscall*)(float*, int);
using t_AdvanceAnimClock75EE60 = float*(__thiscall*)(float*, int);
using t_ShouldSkipTargetEffect77A260 = int(__thiscall*)(void**);
using t_ShouldRenderPart454450 = BOOL(__thiscall*)(void*, uint8_t);
using t_NetPumpWinMain = int(__thiscall*)(void*);
using t_PlaySound = void(__cdecl*)(uint32_t*, int, float, int, float*);
using t_MapTeardown = void(__thiscall*)(void*);
using t_FreeAniRecord = void(__thiscall*)(void*);
using t_ResLookupLower = char*(__thiscall*)(uint32_t*, char*);
using t_ResRegister = char(__thiscall*)(uint32_t*, char*);
using t_BoneNameLookup = int(__thiscall*)(uint32_t*, const char*);
using t_RpkOpen = FILE*(__thiscall*)(uint32_t*, char*, char*);
using t_RpkExists = int(__thiscall*)(uint32_t*, char*);
using t_RpkSize = int(__thiscall*)(uint32_t*, char*);
using t_RpkOpenSingle = FILE*(__thiscall*)(uint8_t*, uint8_t*, char*);
using t_RfsRead = void*(__cdecl*)(char*);
using t_DdsXor = void*(__thiscall*)(char*);
using t_DrawIndexedPrimitive = HRESULT(APIENTRY*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);

t_ResetModelMat oResetModelMat = nullptr;
t_ApplySubmeshMat oApplySubmeshMat = nullptr;
t_HasEquipGlow oHasEquipGlow = nullptr;
t_ApplyMatByName oApplyMatByName = nullptr;
t_ApplyEquipMat911D80 oApplyEquipMat911D80 = nullptr;
t_ApplyEquipMat9122A0 oApplyEquipMat9122A0 = nullptr;
t_LinkModelBones oLinkModelBones = nullptr;
t_SetBoneOverrideMat oSetBoneOverrideMat = nullptr;
t_PlayerBoneCopy oPlayerBoneCopy = nullptr;
t_PlayerProcAnim oPlayerProcAnim = nullptr;
t_PlayerPreAnim oPlayerPreAnim = nullptr;
t_D3DXMatMulThunk oD3DXMatMulThunk = nullptr;
t_D3DXVec3TransThunk oD3DXVec3TransThunk = nullptr;
t_MeshDraw918280 oMeshDraw918280 = nullptr;
t_GlowQueuePush oGlowQueuePush = nullptr;
t_GlowQueueClear oGlowQueueClear = nullptr;
t_EffSlotUpdate oEffSlotUpdate = nullptr;
t_EffProjUpdate oEffProjUpdate = nullptr;
t_TargetUiRender oTargetUiRender = nullptr;
t_FindActor512FC0 oFindActor512FC0 = nullptr;
t_CleanMagicEff7704E0 oCleanMagicEff7704E0 = nullptr;
t_ShouldSkipVisualEffect77A200 oShouldSkipVisualEffect77A200 = nullptr;
t_ActorVisCheck75F490 oActorVisCheck75F490 = nullptr;
t_ActorLosCheck442BF0 oActorLosCheck442BF0 = nullptr;
t_RayLos5C3370 oRayLos5C3370 = nullptr;
t_DispatchEffectEvent782070 oDispatchEffectEvent782070 = nullptr;
t_ActorVisStep513B50 oActorVisStep513B50 = nullptr;
t_Plates1Actor515410 oPlates1Actor515410 = nullptr;
t_Plates2Actor5157D0 oPlates2Actor5157D0 = nullptr;
t_AnimNeedFull440130 oAnimNeedFull440130 = nullptr;
t_ShouldSkipTargetEffect77A260 oShouldSkipTargetEffect77A260 = nullptr;
t_ShouldRenderPart454450 oShouldRenderPart454450 = nullptr;
t_NetPumpWinMain oNetPumpWinMain = nullptr;
t_PlaySound oPlaySound = nullptr;
t_MapTeardown oMapTeardown = nullptr;
t_FreeAniRecord oFreeAniRecord = nullptr;
t_ResLookupLower oResLookupLower = nullptr;
t_ResRegister oResRegister = nullptr;
t_BoneNameLookup oBoneNameLookup = nullptr;
t_RpkOpen oRpkOpen = nullptr;
t_RpkExists oRpkExists = nullptr;
t_RpkSize oRpkSize = nullptr;
t_RpkOpenSingle oRpkOpenSingle = nullptr;
t_RfsRead oRfsRead = nullptr;
t_DdsXor oDdsXor1 = nullptr;
t_DdsXor oDdsXor2 = nullptr;
t_DrawIndexedPrimitive oDrawIndexedPrimitive = nullptr;

bool g_profileCaptureActive = false;
RfPhaseCounters g_phaseCounters{};
uint64_t g_markFrameStartTsc = 0;
uint64_t g_markMapStartTsc = 0;
uint64_t g_markEff1StartTsc = 0;
uint64_t g_markEff2StartTsc = 0;
uint64_t g_markUiStartTsc = 0;
uint32_t g_bonesTimerDepth = 0;
uint32_t g_matTimerDepth = 0;

const uint32_t* g_cachedBoneMgrSelf = nullptr;
uintptr_t g_cachedD3DDev = 0;
t_SetVsConstF g_cachedSetVsConstF = nullptr;
void* g_cachedCrowdHandle = nullptr;

using t_TimeGetTime = DWORD(WINAPI*)();
t_TimeGetTime g_fnTimeGetTime = nullptr;
bool g_timeGetTimeResolved = false;
DWORD g_frameTimeMs = 0;
uint32_t g_charMgrGen = 1u;
bool g_plateDrewThisCall = false;
bool g_inVisCheckSkipLos = false;
bool g_inRenderActor = false;
bool g_inActorDraw = false;
bool g_renderActorPriority = false;
float g_renderActorDistSq = 0.0f;
uint32_t g_glowQueuesThisFrame = 0u;
uint32_t g_plates2ThisFrame = 0u;
const void* g_plates1PrevalidatedActor = nullptr;
bool g_sceneScaleCrowdActive = false;

constexpr uint32_t kRenderedSetCap = 2048u;
const void* g_currRenderedSet[kRenderedSetCap]{};
const void* g_prevRenderedSet[kRenderedSetCap]{};

constexpr uint32_t kValidatedModelCap = 2048u;
struct ValidatedPtrEntry {
    uintptr_t ptr = 0u;
    uint32_t gen = 0u;
};
ValidatedPtrEntry g_validatedModelSet[kValidatedModelCap]{};
constexpr uint32_t kValidatedActorCap = 2048u;
ValidatedPtrEntry g_validatedActorSet[kValidatedActorCap]{};
uint32_t g_validatedFrameGen = 1u;

struct InFrustumEntry {
    const void* actor = nullptr;
    uint32_t gen = 0u;
};
InFrustumEntry g_inFrustumSetA[kRenderedSetCap]{};
InFrustumEntry g_inFrustumSetB[kRenderedSetCap]{};
InFrustumEntry* g_currInFrustumSet = g_inFrustumSetA;
InFrustumEntry* g_prevInFrustumSet = g_inFrustumSetB;
uint32_t g_inFrustumCurrGen = 2u;
uint32_t g_inFrustumPrevGen = 1u;
struct VisCheckCacheEntry {
    uintptr_t actor = 0;
    DWORD lastMs = 0;
};
constexpr uint32_t kVisCheckCacheCap = 4096u;
VisCheckCacheEntry g_visCheckCache[kVisCheckCacheCap]{};
bool g_f9ProfilerLock = false;
uint64_t g_diagVisCacheHits = 0;
uint32_t g_diagActor1117Seen = 0;
uint32_t g_diagActor146Mask = 0;
uint64_t g_diagMatA5Hits = 0;
uint64_t g_diagShadowsCycles = 0;
uint64_t g_diagRenderActCycles = 0;
uint64_t g_diagUpdVisCycles = 0;
uint64_t g_diagLinkBonesCycles = 0;
uint64_t g_diagBoneOvrCycles = 0;
uint64_t g_diagSpineCycles = 0;
uint64_t g_diagAdvClkCycles = 0;
constexpr float kDistSq6m = 60.0f * 60.0f;
constexpr float kDistSq12m = 120.0f * 120.0f;
struct ValidatedVecRange { uintptr_t first = 0; uintptr_t last = 0; };
ValidatedVecRange g_stage1VecRanges[12]{};
uint32_t g_stage1VecRangeCount = 0u;
uint32_t g_stage1VecRangeFrame = 0u;
struct ActiveBoneOverride {
    uintptr_t modelAddr = 0;
    uintptr_t cap = 0;
    void** slotArr = nullptr;
};
constexpr uint32_t kMaxActiveBoneOverrides = 16u;
ActiveBoneOverride g_activeBoneOverrides[kMaxActiveBoneOverrides]{};
uint32_t g_activeBoneOverrideCount = 0u;

// Stage G 32-bit _BitScanForward Rigid-Submesh Bitmask Cache:
// avoids 5,803-byte stride walks on skinned-only models during hkPlayerBoneCopy(a4 == 0).
struct ModelRigidMaskEntry {
    uintptr_t modelAddr = 0u;
    uintptr_t submeshBase = 0u;
    uint32_t submeshCount = 0u;
    uint32_t rigidMaskLo = 0u;
    uint32_t rigidMaskHi = 0u;
    bool allValid = false;
    bool valid = false;
};
constexpr uint32_t kModelRigidMaskCap = 512u;
ModelRigidMaskEntry g_modelRigidMaskCache[kModelRigidMaskCap]{};

// Stage G Compact 3.0 MiB Linear Bump AoS Bone Arena:
// 64 KB index table (4096 * 16B on x86) + 3.0 MiB contiguous float bump arena (786,432 floats),
// O(1) per-frame reset via ResetAosBoneArenaFrame().
constexpr uint32_t kAosBoneIdxCap = 4096u;
constexpr uint32_t kAosBoneMaxPerEntry = 30u;
constexpr uint32_t kAosBoneArenaFloats = 786432u; // 3.0 MiB
struct AosBoneIdxEntry {
    uintptr_t slotArrAddr = 0u;
    uint16_t subIdx = 0u;
    uint16_t boneCount = 0u;
    uint32_t arenaOffset = 0u;
    uint32_t gen = 0u;
};
AosBoneIdxEntry g_aosBoneIdx[kAosBoneIdxCap]{};
std::unique_ptr<float[]> g_aosBoneArena;
uint32_t g_aosBoneArenaUsed = 0u;
uint32_t g_aosBoneArenaGen = 1u;

inline float* EnsureAosBoneArena() {
    if (!g_aosBoneArena) {
        g_aosBoneArena.reset(new (std::nothrow) float[kAosBoneArenaFloats]);
    }
    return g_aosBoneArena.get();
}

inline void ResetAosBoneArenaFrame() {
    g_aosBoneArenaUsed = 0u;
    if (++g_aosBoneArenaGen == 0u) {
        std::memset(g_aosBoneIdx, 0, sizeof(g_aosBoneIdx));
        g_aosBoneArenaGen = 1u;
    }
}

inline uint32_t HashAosBoneKey(uintptr_t slotArrAddr, uint32_t subIdx) {
    uint32_t h = static_cast<uint32_t>(slotArrAddr >> 4u) ^ (subIdx * 0x9E3779B1u);
    h ^= h >> 16u;
    h *= 0x85EBCA6Bu;
    return h & (kAosBoneIdxCap - 1u);
}

inline float* LookupAosBoneArena(uintptr_t slotArrAddr, uint32_t subIdx, uint32_t boneCount) {
    float* arena = g_aosBoneArena.get();
    if (!arena || !slotArrAddr || boneCount == 0u || boneCount > kAosBoneMaxPerEntry || subIdx > 0xFFFFu) {
        return nullptr;
    }
    const uint32_t gen = g_aosBoneArenaGen;
    const uint32_t base = HashAosBoneKey(slotArrAddr, subIdx);
    for (uint32_t p = 0u; p < 8u; ++p) {
        const uint32_t idx = (base + p) & (kAosBoneIdxCap - 1u);
        const AosBoneIdxEntry& m = g_aosBoneIdx[idx];
        if (m.gen != gen) return nullptr;
        if (m.slotArrAddr == slotArrAddr && m.subIdx == subIdx && m.boneCount == boneCount) {
            return arena + m.arenaOffset;
        }
    }
    return nullptr;
}

inline float* AllocAosBoneArena(uintptr_t slotArrAddr, uint32_t subIdx, uint32_t boneCount) {
    float* arena = EnsureAosBoneArena();
    if (!arena || !slotArrAddr || boneCount == 0u || boneCount > kAosBoneMaxPerEntry || subIdx > 0xFFFFu) {
        return nullptr;
    }
    const uint32_t floatCount = boneCount * 16u;
    const uint32_t gen = g_aosBoneArenaGen;
    const uint32_t base = HashAosBoneKey(slotArrAddr, subIdx);
    for (uint32_t p = 0u; p < 8u; ++p) {
        const uint32_t idx = (base + p) & (kAosBoneIdxCap - 1u);
        AosBoneIdxEntry& m = g_aosBoneIdx[idx];
        if (m.gen == gen && m.slotArrAddr == slotArrAddr && m.subIdx == subIdx) {
            if (m.boneCount >= boneCount) {
                m.boneCount = static_cast<uint16_t>(boneCount);
                return arena + m.arenaOffset;
            }
            if (g_aosBoneArenaUsed + floatCount > kAosBoneArenaFloats) return nullptr;
            const uint32_t off = g_aosBoneArenaUsed;
            g_aosBoneArenaUsed += floatCount;
            m.arenaOffset = off;
            m.boneCount = static_cast<uint16_t>(boneCount);
            return arena + off;
        }
        if (m.gen != gen) {
            if (g_aosBoneArenaUsed + floatCount > kAosBoneArenaFloats) return nullptr;
            const uint32_t off = g_aosBoneArenaUsed;
            g_aosBoneArenaUsed += floatCount;
            m.slotArrAddr = slotArrAddr;
            m.subIdx = static_cast<uint16_t>(subIdx);
            m.boneCount = static_cast<uint16_t>(boneCount);
            m.arenaOffset = off;
            m.gen = gen;
            return arena + off;
        }
    }
    return nullptr;
}

float g_cameraWorldPos[3]{};
bool g_cameraPosValid = false;
float g_frustumPlanes[6][4]{};
bool g_frustumValid = false;

WarFrameGovernor g_governor;
LARGE_INTEGER g_qpcFreq{};
LARGE_INTEGER g_lastPresentQpc{};
bool g_qpcReady = false;

void* g_lastNetMgr = nullptr;
DWORD g_lastNetPumpMs = 0u;
bool g_inNetPump = false;

struct SoundDedupEntry {
    uint32_t idHash = 0u;
    DWORD lastPlayMs = 0u;
};
constexpr uint32_t kSoundDedupCap = 128u;
SoundDedupEntry g_soundDedup[kSoundDedupCap]{};

constexpr uint8_t kStage1FlagInFrustum = 1u << 0;
constexpr uint8_t kStage1FlagPlayerBone = 1u << 1;
constexpr uint8_t kStage1FlagHasDist = 1u << 2;
constexpr uint8_t kStage1FlagWasRendered = 1u << 3;
constexpr uint8_t kStage1FlagPriority = 1u << 4;
constexpr uint8_t kStage1FlagPrevInFrustum = 1u << 5;
constexpr uint8_t kStage1FlagAnimSkip = 1u << 6;
constexpr uint8_t kStage1FlagRoom4472 = 1u << 7;
struct Stage1ActorEntry {
    const void* actor = nullptr;
    float distSq = 0.0f;
    uint32_t frameGen = 0u;
    uint8_t flags = 0u;
};
constexpr uint32_t kStage1VisCap = 2048u;
Stage1ActorEntry g_stage1VisMap[kStage1VisCap]{};
uint32_t g_stage1FrameGen = 1u;

std::mutex g_deferredAniMutex;
std::vector<void*> g_deferredAniFrees;
std::atomic<bool> g_stage2WorkersRunning{false};
std::atomic<bool> g_stage2ParityVerified{false};
std::atomic<bool> g_stage2ParityFailed{false};

RfsCache::LruByteCache g_rfsPayloadCache(32u * 1024u * 1024u);
RfsCache::LruHandlePool g_rfsHandlePool(32u);
RfsCache::RpkDirectoryIndex g_rpkIndex;

struct ResLowerCacheEntry {
    const void* mgr = nullptr;
    uintptr_t vecBegin = 0;
    uintptr_t vecEnd = 0;
    uint32_t nameHash = 0;
    uint32_t mgrGen = 0;
    char* result = nullptr;
    bool valid = false;
};
constexpr uint32_t kResLowerCacheCap = 4096u;
ResLowerCacheEntry g_resLowerCache[kResLowerCacheCap]{};
uint32_t g_resLowerMgrGen = 1u;

struct ResLowerPtrL1Entry {
    const void* mgr = nullptr;
    const char* ptr = nullptr;
    uintptr_t vecBegin = 0;
    uintptr_t vecEnd = 0;
    uint32_t mgrGen = 0;
    char* result = nullptr;
};
constexpr uint32_t kResLowerPtrL1Cap = 1024u;
ResLowerPtrL1Entry g_resLowerPtrL1[kResLowerPtrL1Cap]{};

struct BoneNameCache908Entry {
    const void* mgr = nullptr;
    uintptr_t vecBegin = 0;
    uintptr_t vecEnd = 0;
    uint32_t nameHash = 0;
    int result = 0;
    bool valid = false;
};
constexpr uint32_t kBoneNameCache908Cap = 2048u;
BoneNameCache908Entry g_boneNameCache908[kBoneNameCache908Cap]{};

struct BoneNamePtrL1Entry {
    const void* mgr = nullptr;
    const char* ptr = nullptr;
    uintptr_t vecBegin = 0;
    uintptr_t vecEnd = 0;
    int result = 0;
};
constexpr uint32_t kBoneNamePtrL1Cap = 1024u;
BoneNamePtrL1Entry g_boneNamePtrL1[kBoneNamePtrL1Cap]{};

uintptr_t g_mainRdataStart = 0u;
uintptr_t g_mainRdataEnd = 0u;
bool g_mainRdataResolved = false;

// Stage G Conditional Strict-Invariant P5-v2 (Direct-to-CrowdInstBucket Replay)
constexpr uint32_t kMaxP5v2SubDraws = 16u;
constexpr uint32_t kP5v2TemplateCap = 512u;
struct P5v2SubDraw {
    uint32_t subIdx = 0u;
    uint32_t boneCount = 0u;
    uint32_t bucketIdx = 0xFFFFFFFFu;
    uint32_t baseOffset = 0u;
    uint64_t baseHash = 0ull;
};
struct P5v2Template {
    uintptr_t modelAddr = 0u;
    uint64_t matSig = 0ull;
    uint32_t frame = 0u;
    uint8_t state = 0u; // 0=empty, 1=actor1_captured, 2=proven_ready, 3=rejected
    uint32_t drawCount = 0u;
    P5v2SubDraw draws[kMaxP5v2SubDraws]{};
};
P5v2Template g_p5v2Templates[kP5v2TemplateCap]{};

struct P5v2BoneUploadRec {
    uint32_t subIdx = 0u;
    uint32_t boneCount = 0u;
    bool hasMatA5 = false;
    float matA4[16]{};
};
bool g_p5v2CaptureActive = false;
bool g_p5v2CaptureOverflow = false;
uint32_t g_p5v2CaptureUploadCount = 0u;
P5v2BoneUploadRec g_p5v2CaptureUploads[kMaxP5v2SubDraws]{};

constexpr uint32_t kMaxP5SubDraws = 16u;
struct CapturedP5Model {
    uintptr_t modelAddr = 0;
    bool captured = false;
    bool eligible = false;
    uint32_t drawCount = 0;
    Synaptix::Client::Renderer::BridgeCrowdMeshPacket packets[kMaxP5SubDraws]{};
};
constexpr uint32_t kCapturedP5Cap = 1024u;
CapturedP5Model g_capturedP5Models[kCapturedP5Cap]{};
bool g_dipHookInstalled = false;
CapturedP5Model* g_capturingP5Target = nullptr;

struct DeferredP5Draw {
    void* rendererThis = nullptr;
    void* modelA2 = nullptr;
    float pos3[3]{};
    float rotDeg = 0.0f;
    float scale = 1.0f;
    int a6 = 0;
    int a7 = 0;
    Synaptix::Client::Renderer::BridgeCrowdInstance instance{};
};
struct CrowdBucket {
    Synaptix::Client::Renderer::BridgeCrowdMeshPacket packet{};
    std::vector<DeferredP5Draw> draws;
};
std::vector<CrowdBucket> g_p5CrowdBuckets;

DWORD GetTimeMs() {
    if (!g_timeGetTimeResolved) {
        g_timeGetTimeResolved = true;
        HMODULE winmm = GetModuleHandleW(L"winmm.dll");
        if (!winmm) winmm = LoadLibraryW(L"winmm.dll");
        if (winmm) {
            g_fnTimeGetTime = reinterpret_cast<t_TimeGetTime>(GetProcAddress(winmm, "timeGetTime"));
        }
    }
    return g_fnTimeGetTime ? g_fnTimeGetTime() : GetTickCount();
}

void InsertRenderedActor(const void* actor) {
    if (!actor) return;
    const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 5u) * 2654435761u) & (kRenderedSetCap - 1u);
    for (uint32_t p = 0; p < 32u; ++p) {
        const uint32_t slot = (h + p) & (kRenderedSetCap - 1u);
        if (!g_currRenderedSet[slot] || g_currRenderedSet[slot] == actor) {
            g_currRenderedSet[slot] = actor;
            return;
        }
    }
    g_currRenderedSet[h] = actor;
}

bool WasRenderedLastFrame(const void* actor) {
    if (!actor) return false;
    const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 5u) * 2654435761u) & (kRenderedSetCap - 1u);
    for (uint32_t p = 0; p < 32u; ++p) {
        const uint32_t slot = (h + p) & (kRenderedSetCap - 1u);
        const void* entry = g_prevRenderedSet[slot];
        if (!entry) return false;
        if (entry == actor) return true;
    }
    return false;
}

inline bool WasInFrustumLastFrame(const void* actor) {
    if (!actor) return false;
    const uint32_t gen = g_inFrustumPrevGen;
    const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 5u) * 2654435761u) & (kRenderedSetCap - 1u);
    for (uint32_t p = 0u; p < 12u; ++p) {
        const InFrustumEntry& e = g_prevInFrustumSet[(h + p) & (kRenderedSetCap - 1u)];
        if (e.gen != gen) return false;
        if (e.actor == actor) return true;
    }
    return false;
}

inline void MarkInFrustumThisFrame(const void* actor) {
    if (!actor) return;
    const uint32_t gen = g_inFrustumCurrGen;
    const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 5u) * 2654435761u) & (kRenderedSetCap - 1u);
    for (uint32_t p = 0u; p < 12u; ++p) {
        InFrustumEntry& e = g_currInFrustumSet[(h + p) & (kRenderedSetCap - 1u)];
        if (e.gen != gen || e.actor == actor) {
            e.actor = actor;
            e.gen = gen;
            return;
        }
    }
    g_currInFrustumSet[h] = {actor, gen};
}

bool IsModelValidatedThisFrame(uintptr_t modelAddr) {
    if (!modelAddr) return false;
    const uint32_t gen = g_validatedFrameGen;
    const uint32_t h = (static_cast<uint32_t>(modelAddr >> 5u) * 2654435761u) & (kValidatedModelCap - 1u);
    for (uint32_t p = 0; p < 8u; ++p) {
        const ValidatedPtrEntry& e = g_validatedModelSet[(h + p) & (kValidatedModelCap - 1u)];
        if (e.gen != gen) return false;
        if (e.ptr == modelAddr) return true;
    }
    return false;
}

void MarkModelValidatedThisFrame(uintptr_t modelAddr) {
    if (!modelAddr) return;
    const uint32_t gen = g_validatedFrameGen;
    const uint32_t h = (static_cast<uint32_t>(modelAddr >> 5u) * 2654435761u) & (kValidatedModelCap - 1u);
    for (uint32_t p = 0; p < 8u; ++p) {
        ValidatedPtrEntry& e = g_validatedModelSet[(h + p) & (kValidatedModelCap - 1u)];
        if (e.gen != gen || e.ptr == modelAddr) {
            e.ptr = modelAddr;
            e.gen = gen;
            return;
        }
    }
    g_validatedModelSet[h] = {modelAddr, gen};
}

bool IsActorValidatedThisFrame(uintptr_t actorAddr) {
    if (!actorAddr) return false;
    const uint32_t gen = g_validatedFrameGen;
    const uint32_t h = (static_cast<uint32_t>(actorAddr >> 5u) * 2654435761u) & (kValidatedActorCap - 1u);
    for (uint32_t p = 0; p < 8u; ++p) {
        const ValidatedPtrEntry& e = g_validatedActorSet[(h + p) & (kValidatedActorCap - 1u)];
        if (e.gen != gen) return false;
        if (e.ptr == actorAddr) return true;
    }
    return false;
}

void MarkActorValidatedThisFrame(uintptr_t actorAddr) {
    if (!actorAddr) return;
    const uint32_t gen = g_validatedFrameGen;
    const uint32_t h = (static_cast<uint32_t>(actorAddr >> 5u) * 2654435761u) & (kValidatedActorCap - 1u);
    for (uint32_t p = 0; p < 8u; ++p) {
        ValidatedPtrEntry& e = g_validatedActorSet[(h + p) & (kValidatedActorCap - 1u)];
        if (e.gen != gen || e.ptr == actorAddr) {
            e.ptr = actorAddr;
            e.gen = gen;
            return;
        }
    }
    g_validatedActorSet[h] = {actorAddr, gen};
}

struct ScopedPhaseTimer {
    uint64_t* target = nullptr;
    uint64_t start = 0;
    explicit ScopedPhaseTimer(uint64_t& dst) {
        if (g_profileCaptureActive) {
            target = &dst;
            start = __rdtsc();
        }
    }
    ~ScopedPhaseTimer() {
        if (target) {
            *target += (__rdtsc() - start);
        }
    }
};

uint8_t g_currentActorBoneLodMode = 0;

struct AzirangEmitterSlot {
    int emitter = 0;
    uint32_t count = 0;
};

constexpr uint32_t kMaxTrackedEmitters = 32;
AzirangEmitterSlot g_azirangEmitters[kMaxTrackedEmitters]{};
uint32_t g_azirangEmitterCount = 0;
uint32_t g_azirangTotalThisFrame = 0;

uintptr_t g_base = 0;
uint32_t g_frameCounter = 0;
uint32_t g_actorsThisFrame = 0;
uint32_t g_renderedActorsThisFrame = 0;
uint32_t g_lastFrameActors = 0;
uint32_t g_nameplatesThisFrame = 0;
uint32_t g_particlesThisFrame = 0;
uint32_t g_skillEffectsThisFrame = 0;
uint32_t g_actorLightsThisFrame = 0;
bool g_inNameplate = false;
bool g_initialized = false;

bool g_frameGlobalsReady = false;
const void* g_localPlayer = nullptr;
float g_localPos[3] = {0.0f, 0.0f, 0.0f};
bool g_localPosValid = false;
void* g_targetMgr = nullptr;
bool g_targetMgrValid = false;

void EnsureFrameGlobals() {
    if (g_frameGlobalsReady) return;
    g_frameGlobalsReady = true;
    g_frameTimeMs = GetTimeMs();
    g_localPlayer = nullptr;
    g_localPosValid = false;
    g_targetMgr = nullptr;
    g_targetMgrValid = false;
    g_cameraPosValid = false;
    g_frustumValid = false;
    if (!g_base) return;

    const uintptr_t ppLocal = g_base + kRvaLocalPlayerPtr;
    if (SafeRead::Readable(ppLocal, sizeof(uintptr_t))) {
        const uintptr_t local = *reinterpret_cast<const uintptr_t*>(ppLocal);
        if (local && SafeRead::Readable(local + 80, 12)) {
            const float* p = reinterpret_cast<const float*>(local + 80);
            g_localPlayer = reinterpret_cast<const void*>(local);
            g_localPos[0] = p[0];
            g_localPos[1] = p[1];
            g_localPos[2] = p[2];
            g_localPosValid = true;
        }
    }

    const uintptr_t camPosAddr = g_base + kRvaCamInvView + 48u;
    if (SafeRead::Readable(camPosAddr, 12)) {
        const float* cp = reinterpret_cast<const float*>(camPosAddr);
        if (std::isfinite(cp[0]) && std::isfinite(cp[1]) && std::isfinite(cp[2])) {
            g_cameraWorldPos[0] = cp[0];
            g_cameraWorldPos[1] = cp[1];
            g_cameraWorldPos[2] = cp[2];
            g_cameraPosValid = true;
        }
    }

    const uintptr_t frustumAddr = g_base + kRvaFrustumPlanes;
    if (SafeRead::Readable(frustumAddr, sizeof(g_frustumPlanes))) {
        std::memcpy(g_frustumPlanes, reinterpret_cast<const void*>(frustumAddr), sizeof(g_frustumPlanes));
        bool ok = true;
        for (int i = 0; i < 6 && ok; ++i) {
            const float normSq = g_frustumPlanes[i][0] * g_frustumPlanes[i][0] +
                                 g_frustumPlanes[i][1] * g_frustumPlanes[i][1] +
                                 g_frustumPlanes[i][2] * g_frustumPlanes[i][2];
            if (!std::isfinite(normSq) || !std::isfinite(g_frustumPlanes[i][3]) || normSq < 1e-6f) {
                ok = false;
            }
        }
        g_frustumValid = ok;
    }

    const uintptr_t ppMgr = g_base + kRvaTargetMgrPtr;
    if (SafeRead::Readable(ppMgr, sizeof(uintptr_t))) {
        g_targetMgr = *reinterpret_cast<void* const*>(ppMgr);
        g_targetMgrValid = (g_targetMgr != nullptr) &&
                           SafeRead::Readable(reinterpret_cast<uintptr_t>(g_targetMgr), sizeof(int32_t) * 2u);
    }
}

inline bool LookupStage1ActorEx(const void* actor, float& outDistSq, bool& outInFrustum, uint8_t& outFlags) {
    if (!actor) return false;
    const uint32_t gen = g_stage1FrameGen;
    const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 5u) * 2654435761u) & (kStage1VisCap - 1u);
    for (uint32_t p = 0; p < 16u; ++p) {
        const Stage1ActorEntry& e = g_stage1VisMap[(h + p) & (kStage1VisCap - 1u)];
        if (e.frameGen != gen) return false;
        if (e.actor == actor) {
            outDistSq = e.distSq;
            outInFrustum = (e.flags & kStage1FlagInFrustum) != 0u;
            outFlags = e.flags;
            return true;
        }
    }
    return false;
}

inline bool LookupStage1ActorEx(const void* actor, float& outDistSq, uint8_t& outFlags) {
    bool dummyFrustum = true;
    return LookupStage1ActorEx(actor, outDistSq, dummyFrustum, outFlags);
}

inline bool LookupStage1Actor(const void* actor, float& outDistSq, bool& outInFrustum) {
    uint8_t dummyFlags = 0u;
    return LookupStage1ActorEx(actor, outDistSq, outInFrustum, dummyFlags);
}

inline bool IsActorInFrustumValidated(const void* actor, float radius = 25.0f) {
    if (!g_frustumValid || !actor) return true;
    float dummyDist = 0.0f;
    bool cachedFrustum = true;
    if (LookupStage1Actor(actor, dummyDist, cachedFrustum)) {
        return cachedFrustum;
    }
    const float* p = reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(actor) + 80u);
    return IsSphereInFrustum(g_frustumPlanes, p[0], p[1] + 10.0f, p[2], radius);
}

void FlushDeferredAniFrees() {
    std::vector<void*> toFree;
    {
        std::lock_guard<std::mutex> lock(g_deferredAniMutex);
        if (g_deferredAniFrees.empty()) return;
        toFree.swap(g_deferredAniFrees);
    }
    if (oFreeAniRecord) {
        for (void* ptr : toFree) {
            if (ptr) oFreeAniRecord(ptr);
        }
    }
}

void PumpNetworkIfSlowFrame() {
    if (g_inNetPump || !oNetPumpWinMain) return;
    if (GetCurrentThreadId() != Core::ThreadOptimizer::GetMainThreadId()) return;
    void* mgr = g_lastNetMgr;
    if (!mgr && g_base) {
        const uintptr_t ppNet = g_base + kRvaNetMgrPtr;
        if (SafeRead::Readable(ppNet, sizeof(void*))) {
            mgr = *reinterpret_cast<void* const*>(ppNet);
        }
    }
    if (!mgr) return;
    const DWORD now = GetTimeMs();
    if (now - g_lastNetPumpMs >= 12u) {
        g_inNetPump = true;
        g_lastNetPumpMs = now;
        oNetPumpWinMain(mgr);
        g_inNetPump = false;
    }
}

using t_HasFlag = int(__thiscall*)(const void*, int);

inline bool IsSelectedTargetValidated(const void* actor) {
    if (!g_targetMgrValid || !actor) return false;
    const auto* tm = static_cast<const int32_t*>(g_targetMgr);
    const auto* ai = static_cast<const int32_t*>(actor);
    return ai[146] == tm[0] && ai[2] == tm[1];
}

inline bool ComputeActorDistSqValidated(const void* actor, float& outDistSq) {
    outDistSq = 0.0f;
    if (!actor || !g_localPosValid) return false;
    if (actor == g_localPlayer) return true;
    const float* p = reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(actor) + 80u);
    const float dx = p[0] - g_localPos[0];
    const float dy = p[1] - g_localPos[1];
    const float dz = p[2] - g_localPos[2];
    outDistSq = dx * dx + dy * dy + dz * dz;
    return true;
}

inline t_HasFlag ResolveActorFlagFnValidated(const void* actor) {
    const uintptr_t vtable = *reinterpret_cast<const uintptr_t*>(actor);
    if (!vtable) return nullptr;
    struct VtableFlagEntry { uintptr_t vt = 0; t_HasFlag fn = nullptr; };
    static VtableFlagEntry s_vtCache[8]{};
    static uint32_t s_vtNext = 0u;
    for (uint32_t i = 0; i < 8u; ++i) {
        if (s_vtCache[i].vt == vtable) return s_vtCache[i].fn;
    }
    if (!SafeRead::Readable(vtable + 64u, sizeof(uintptr_t))) return nullptr;
    const t_HasFlag fn = *reinterpret_cast<const t_HasFlag*>(vtable + 64u);
    s_vtCache[s_vtNext & 7u] = {vtable, fn};
    ++s_vtNext;
    return fn;
}

bool IsSelectedTargetActor(const void* actor) {
    if (!g_base || !actor) return false;
    EnsureFrameGlobals();
    if (g_targetMgrValid) {
        if (!SafeRead::Readable(reinterpret_cast<uintptr_t>(actor), 588u)) return false;
        return IsSelectedTargetValidated(actor);
    }
    if (!g_targetMgr) return false;
    const auto fn = reinterpret_cast<t_IsSelectedTarget>(g_base + kRvaIsSelectedTarget);
    return fn(g_targetMgr, actor) != FALSE;
}

inline bool IsPriorityActorValidated(const void* actor) {
    if (!actor) return false;
    if (g_localPosValid && actor == g_localPlayer) return true;
    return g_targetMgrValid ? IsSelectedTargetValidated(actor) : IsSelectedTargetActor(actor);
}

bool ComputeDistSqToLocal(const float* worldPos3, float& outDistSq) {
    outDistSq = 0.0f;
    EnsureFrameGlobals();
    if (!g_localPosValid) return false;
    const float dx = worldPos3[0] - g_localPos[0];
    const float dy = worldPos3[1] - g_localPos[1];
    const float dz = worldPos3[2] - g_localPos[2];
    outDistSq = dx * dx + dy * dy + dz * dz;
    return true;
}

bool ComputeActorDistSq(const void* actor, float& outDistSq) {
    outDistSq = 0.0f;
    if (!actor) return false;
    EnsureFrameGlobals();
    if (!g_localPosValid) return false;
    if (actor == g_localPlayer) {
        outDistSq = 0.0f;
        return true;
    }
    const uintptr_t addr = reinterpret_cast<uintptr_t>(actor);
    if (!SafeRead::Readable(addr + 80, 12)) return false;
    const float* p = reinterpret_cast<const float*>(addr + 80);
    const float dx = p[0] - g_localPos[0];
    const float dy = p[1] - g_localPos[1];
    const float dz = p[2] - g_localPos[2];
    outDistSq = dx * dx + dy * dy + dz * dz;
    return true;
}

bool GetActorFlag(const void* actor, int flag) {
    if (!actor) return false;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(actor);
    if (!SafeRead::Readable(addr, sizeof(uintptr_t))) return false;
    const uintptr_t vtable = *reinterpret_cast<const uintptr_t*>(addr);
    if (!vtable || !SafeRead::Readable(vtable + 64, sizeof(uintptr_t))) return false;
    using t_HasFlag = int(__thiscall*)(const void*, int);
    const auto fn = *reinterpret_cast<const t_HasFlag*>(vtable + 64);
    if (!fn) return false;
    return fn(actor, flag) != 0;
}

inline void MulMat4RegsSSE2(const float* a, const float* b, __m128& r0, __m128& r1, __m128& r2, __m128& r3) {
    const __m128 b0 = _mm_loadu_ps(b + 0);
    const __m128 b1 = _mm_loadu_ps(b + 4);
    const __m128 b2 = _mm_loadu_ps(b + 8);
    const __m128 b3 = _mm_loadu_ps(b + 12);
    auto mulRow = [&](const float* ar) -> __m128 {
        return _mm_add_ps(
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(ar[0]), b0), _mm_mul_ps(_mm_set1_ps(ar[1]), b1)),
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(ar[2]), b2), _mm_mul_ps(_mm_set1_ps(ar[3]), b3)));
    };
    r0 = mulRow(a + 0);
    r1 = mulRow(a + 4);
    r2 = mulRow(a + 8);
    r3 = mulRow(a + 12);
}

inline void MulMat4SSE2(float* out, const float* a, const float* b) {
    __m128 r0, r1, r2, r3;
    MulMat4RegsSSE2(a, b, r0, r1, r2, r3);
    _mm_storeu_ps(out + 0, r0);
    _mm_storeu_ps(out + 4, r1);
    _mm_storeu_ps(out + 8, r2);
    _mm_storeu_ps(out + 12, r3);
}

__forceinline void MulMat4HoistedSSE2(float* __restrict out, const float* __restrict a,
                                      const __m128& b0, const __m128& b1,
                                      const __m128& b2, const __m128& b3) {
    auto mulRow = [&](const float* ar) -> __m128 {
        return _mm_add_ps(
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(ar[0]), b0), _mm_mul_ps(_mm_set1_ps(ar[1]), b1)),
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(ar[2]), b2), _mm_mul_ps(_mm_set1_ps(ar[3]), b3)));
    };
    _mm_storeu_ps(out + 0, mulRow(a + 0));
    _mm_storeu_ps(out + 4, mulRow(a + 4));
    _mm_storeu_ps(out + 8, mulRow(a + 8));
    _mm_storeu_ps(out + 12, mulRow(a + 12));
}

inline void OverrideRow3WithA5SSE2(float* out, const float* a, const float* a5) {
    const __m128 b0 = _mm_loadu_ps(a5 + 0);
    const __m128 b1 = _mm_loadu_ps(a5 + 4);
    const __m128 b2 = _mm_loadu_ps(a5 + 8);
    const __m128 b3 = _mm_loadu_ps(a5 + 12);
    const float* ar = a + 12;
    __m128 r3 = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(_mm_set1_ps(ar[0]), b0), _mm_mul_ps(_mm_set1_ps(ar[1]), b1)),
        _mm_add_ps(_mm_mul_ps(_mm_set1_ps(ar[2]), b2), _mm_mul_ps(_mm_set1_ps(ar[3]), b3)));
    alignas(16) float tmp[4];
    _mm_store_ps(tmp, r3);
    out[12] = tmp[0];
    out[13] = tmp[1];
    out[14] = tmp[2];
}

float* __cdecl hkMatMulD3DX(float* out, const float* a, const float* b) {
    if (!out || !a || !b) {
        return oMatMulD3DX(out, a, b);
    }
    MulMat4SSE2(out, a, b);
    return out;
}

float* __cdecl hkMatMulR3(float* out, const float* a2, const float* a3) {
    if (!out || !a2 || !a3) {
        return oMatMulR3(out, a2, a3);
    }
    MulMat4SSE2(out, a3, a2);
    return const_cast<float*>(a3);
}

float* __cdecl hkTransformAffineR3(float* out3, const float* v, const float* m) {
    if (!out3 || !v || !m) {
        return oTransformAffineR3(out3, v, m);
    }
    const __m128 vx = _mm_set1_ps(v[0]);
    const __m128 vy = _mm_set1_ps(v[1]);
    const __m128 vz = _mm_set1_ps(v[2]);
    const __m128 m0 = _mm_loadu_ps(m + 0);
    const __m128 m1 = _mm_loadu_ps(m + 4);
    const __m128 m2 = _mm_loadu_ps(m + 8);
    const __m128 m3 = _mm_loadu_ps(m + 12);
    const __m128 res = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(vx, m0), _mm_mul_ps(vy, m1)),
        _mm_add_ps(_mm_mul_ps(vz, m2), m3));
    alignas(16) float tmp[4];
    _mm_store_ps(tmp, res);
    out3[0] = tmp[0];
    out3[1] = tmp[1];
    out3[2] = tmp[2];
    return const_cast<float*>(m);
}

int __cdecl hkTransformProjR3(float* out4, const float* m, const float* v, const float* off3) {
    if (!out4 || !m || !v || !g_base) {
        return oTransformProjR3(out4, m, v, off3);
    }
    const __m128 vx = _mm_set1_ps(v[0]);
    const __m128 vy = _mm_set1_ps(v[1]);
    const __m128 vz = _mm_set1_ps(v[2]);
    const __m128 m0 = _mm_loadu_ps(m + 0);
    const __m128 m1 = _mm_loadu_ps(m + 4);
    const __m128 m2 = _mm_loadu_ps(m + 8);
    const __m128 m3 = _mm_loadu_ps(m + 12);
    const __m128 res = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(vx, m0), _mm_mul_ps(vy, m1)),
        _mm_add_ps(_mm_mul_ps(vz, m2), m3));
    alignas(16) float t[4];
    _mm_store_ps(t, res);
    const float w = t[3];
    if (w < 5.0f) {
        return -40000;
    }
    if (!off3) {
        return oTransformProjR3(out4, m, v, off3);
    }
    const float invW = 1.0f / w;
    const float xNdc = (t[0] + off3[0]) * invW;
    const float yNdc = (t[1] + off3[1]) * invW;
    const float zNdc = (t[2] + off3[2]) * invW;
    const float scaleX = *reinterpret_cast<const float*>(g_base + kRvaViewportScaleX);
    const float scaleY = *reinterpret_cast<const float*>(g_base + kRvaViewportScaleY);
    const float offX = *reinterpret_cast<const float*>(g_base + kRvaViewportOffX);
    const float offY = *reinterpret_cast<const float*>(g_base + kRvaViewportOffY);
    out4[0] = xNdc * scaleX + offX;
    out4[1] = (1.0f - yNdc) * scaleY + offY;
    out4[2] = zNdc;
    out4[3] = invW;
    return 1;
}

void __fastcall hkProfBegin(void* self, void*) {
    oProfBegin(self);
    if (g_profileCaptureActive) {
        g_markFrameStartTsc = __rdtsc();
        g_markMapStartTsc = 0;
        g_markEff1StartTsc = 0;
        g_markEff2StartTsc = 0;
        g_markUiStartTsc = 0;
    }
}

void __fastcall hkProfMark(void* self, void*, const char* label) {
    const bool isUiFlip = (label && g_base && SafeRead::Readable(reinterpret_cast<uintptr_t>(label), 8) &&
                           std::memcmp(label, "UI,flip", 7) == 0);
    if (g_profileCaptureActive && label && g_base) {
        const uint64_t now = __rdtsc();
        const uintptr_t addr = reinterpret_cast<uintptr_t>(label);
        if (addr == g_base + kRvaMarkMapStart) {
            g_markMapStartTsc = now;
        } else if (addr == g_base + kRvaMarkMapEnd) {
            if (g_markMapStartTsc) {
                g_phaseCounters.mapDrawCycles += (now - g_markMapStartTsc);
                g_markMapStartTsc = 0;
            }
        } else if (addr == g_base + kRvaMarkEff1Start) {
            g_markEff1StartTsc = now;
        } else if (addr == g_base + kRvaMarkEff1End) {
            if (g_markEff1StartTsc) {
                g_phaseCounters.effDraw1Cycles += (now - g_markEff1StartTsc);
                g_markEff1StartTsc = 0;
            }
            g_markEff2StartTsc = now;
        } else if (isUiFlip) {
            if (g_markEff2StartTsc) {
                g_phaseCounters.effDraw2Cycles += (now - g_markEff2StartTsc);
                g_markEff2StartTsc = 0;
            }
        }
    }
    if (isUiFlip) {
        Hooks::D3D::OnBeforeUIFlipRender();
        if (g_profileCaptureActive) {
            g_markUiStartTsc = __rdtsc();
        }
    }
    oProfMark(self, label);
}

unsigned int __fastcall hkProfEnd(void* self, void*) {
    if (g_profileCaptureActive) {
        const uint64_t now = __rdtsc();
        if (g_markUiStartTsc) {
            g_phaseCounters.uiAllCycles += (now - g_markUiStartTsc);
            g_markUiStartTsc = 0;
        }
        if (g_markFrameStartTsc) {
            g_phaseCounters.rfFrameTotalCycles += (now - g_markFrameStartTsc);
            g_markFrameStartTsc = 0;
        }
    }
    return oProfEnd(self);
}

void* __fastcall hkNetUpdate(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.netCycles);
    void* const res = oNetUpdate(self);
    ++g_charMgrGen;
    return res;
}

int __fastcall hkActorMove(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.moveCycles);
    return oActorMove(self);
}

int __fastcall hkActorVis(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.visCycles);
    EnsureFrameGlobals();
    if (++g_stage1FrameGen == 0u) {
        std::memset(g_stage1VisMap, 0, sizeof(g_stage1VisMap));
        g_stage1FrameGen = 1u;
    }
    const uint32_t gen = g_stage1FrameGen;

    if (g_base) {
        const uintptr_t ppCharMgr = g_base + kRvaCharMgrPtr;
        const int* charMgr = SafeRead::Readable(ppCharMgr, sizeof(void*))
                                 ? *reinterpret_cast<const int* const*>(ppCharMgr)
                                 : nullptr;
        if (charMgr && SafeRead::Readable(reinterpret_cast<uintptr_t>(charMgr), 208u)) {
            const float lx = g_localPos[0];
            const float ly = g_localPos[1];
            const float lz = g_localPos[2];
            const bool localValid = g_localPosValid;
            const bool frustumValid = g_frustumValid;
            uint32_t inserted = 0u;
            g_stage1VecRangeCount = 0u;
            g_stage1VecRangeFrame = g_frameCounter;
            for (uint32_t b = 0; b < 12u && inserted < (kStage1VisCap - 64u); ++b) {
                const uintptr_t vecFirst = static_cast<uintptr_t>(charMgr[4u * b + 4u]);
                const uintptr_t vecLast = static_cast<uintptr_t>(charMgr[4u * b + 5u]);
                if (!vecFirst || vecLast <= vecFirst || ((vecLast - vecFirst) & 3u) != 0u)
                    continue;
                const uint32_t bCount = static_cast<uint32_t>((vecLast - vecFirst) >> 2u);
                if (bCount == 0u || bCount > 4096u ||
                    !SafeRead::Readable(vecFirst, static_cast<size_t>(bCount) * 4u))
                    continue;
                if (g_stage1VecRangeCount < 12u) {
                    g_stage1VecRanges[g_stage1VecRangeCount++] = {vecFirst, vecLast};
                }
                void* const* arr = reinterpret_cast<void* const*>(vecFirst);
                for (uint32_t i = 0; i < bCount && inserted < (kStage1VisCap - 64u); ++i) {
                    void* a = arr[i];
                    if (!a) continue;
                    const uintptr_t aAddr = reinterpret_cast<uintptr_t>(a);
                    size_t room = 0u;
                    if (!IsActorValidatedThisFrame(aAddr)) {
                        room = SafeRead::Room(aAddr);
                        if (room < 588u) continue;
                        MarkActorValidatedThisFrame(aAddr);
                    }
                    const float* p = reinterpret_cast<const float*>(aAddr + 80u);
                    const float px = p[0], py = p[1], pz = p[2];
                    float distSq = 0.0f;
                    uint8_t flags = 0u;
                    if (localValid) {
                        const float dx = px - lx;
                        const float dy = py - ly;
                        const float dz = pz - lz;
                        distSq = dx * dx + dy * dy + dz * dz;
                        flags |= kStage1FlagHasDist;
                    }
                    const bool inFrustumNow = !frustumValid || IsSphereInFrustum(g_frustumPlanes, px, py + 10.0f, pz, 25.0f);
                    const bool prevInFrustum = WasInFrustumLastFrame(a);
                    if (inFrustumNow) {
                        flags |= kStage1FlagInFrustum;
                        MarkInFrustumThisFrame(a);
                    }
                    if (prevInFrustum) {
                        flags |= kStage1FlagPrevInFrustum;
                    }
                    if (room >= 4472u) {
                        flags |= kStage1FlagRoom4472;
                    }
                    const bool isPlayerBone =
                        reinterpret_cast<const int32_t*>(a)[146] == 0 &&
                        (room >= 4472u || SafeRead::Readable(aAddr + 1117u * 4u, 4u)) &&
                        reinterpret_cast<const uint32_t*>(a)[1117] != 0u;
                    if (isPlayerBone) {
                        flags |= kStage1FlagPlayerBone;
                    }
                    const bool wasRendered = WasRenderedLastFrame(a);
                    if (wasRendered) {
                        flags |= kStage1FlagWasRendered;
                    }
                    const bool isPriority = IsPriorityActorValidated(a);
                    if (isPriority) {
                        flags |= kStage1FlagPriority;
                    }
                    if (g_lastFrameActors > 50u && !isPriority && isPlayerBone) {
                        const bool trueFrustumEntry = !wasRendered && inFrustumNow && !prevInFrustum;
                        if (!trueFrustumEntry) {
                            const uint32_t phase = static_cast<uint32_t>(aAddr >> 5u) + g_frameCounter;
                            bool animSkip = false;
                            if (!wasRendered) {
                                // Off-screen OR persistently unrendered >14m (governor-culled / occluded): 3.75Hz; <=14m stays 60Hz
                                if (!inFrustumNow || !localValid || distSq > kDistSq14m) {
                                    animSkip = ((phase & 15u) != 0u);
                                }
                            } else if (g_lastFrameActors > 100u && localValid && distSq > kDistSq14m) {
                                if (distSq > kDistSq35m) {
                                    animSkip = ((phase & 3u) != 0u);   // 15Hz >35m
                                } else if (distSq > kDistSq22m) {
                                    animSkip = ((phase % 3u) != 0u);   // 20Hz 22-35m
                                } else {
                                    animSkip = ((phase & 1u) != 0u);   // 30Hz 14-22m
                                }
                            }
                            if (animSkip) {
                                flags |= kStage1FlagAnimSkip;
                            }
                        }
                    }
                    const uint32_t h = (static_cast<uint32_t>(aAddr >> 5u) * 2654435761u) & (kStage1VisCap - 1u);
                    for (uint32_t pr = 0; pr < 16u; ++pr) {
                        Stage1ActorEntry& slot = g_stage1VisMap[(h + pr) & (kStage1VisCap - 1u)];
                        if (slot.frameGen != gen) {
                            slot.actor = a;
                            slot.distSq = distSq;
                            slot.frameGen = gen;
                            slot.flags = flags;
                            ++inserted;
                            break;
                        }
                    }
                }
            }
        }
    }
    return oActorVis(self);
}

int __fastcall hkActorAnim(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.animCycles);
    FlushDeferredAniFrees();
    return oActorAnim(self);
}

void __cdecl hkEffectUpdate() {
    ScopedPhaseTimer timer(g_phaseCounters.effUpdCycles);
    oEffectUpdate();
}

int __fastcall hkActorDraw(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.actDrawCycles);
    PumpNetworkIfSlowFrame();

    const bool p5Active = Hooks::D3D::IsD3D11Active() && Hooks::D3D::g_pd3dDevice != nullptr &&
                          g_lastFrameActors > 20u;
    if (p5Active) {
        Synaptix::Client::Renderer::ResetBridgeCrowdBones(Hooks::D3D::g_pd3dDevice);
        for (auto& b : g_p5CrowdBuckets) {
            b.draws.clear();
        }
        Synaptix::Client::Renderer::BeginBridgeCrowdPass(Hooks::D3D::g_pd3dDevice);
    }

    g_inActorDraw = true;
    const int res = oActorDraw(self);
    g_inActorDraw = false;

    if (p5Active) {
        Synaptix::Client::Renderer::EndBridgeCrowdPass(Hooks::D3D::g_pd3dDevice);
    }

    if (p5Active && !g_p5CrowdBuckets.empty()) {
        IDirect3DDevice9* dev = Hooks::D3D::g_pd3dDevice;
        static std::vector<Synaptix::Client::Renderer::BridgeCrowdInstance> s_instScratch;
        for (auto& b : g_p5CrowdBuckets) {
            if (b.draws.empty()) continue;
            bool submitted = false;
            if (b.draws.size() >= 2u) {
                s_instScratch.clear();
                if (s_instScratch.capacity() < b.draws.size()) {
                    s_instScratch.reserve(b.draws.size());
                }
                for (const auto& d : b.draws) {
                    s_instScratch.push_back(d.instance);
                }
                submitted = Synaptix::Client::Renderer::SubmitBridgeCrowdBatch(
                    dev, b.packet, s_instScratch.data(), static_cast<uint32_t>(s_instScratch.size()));
            }
            if (!submitted) {
                for (auto& d : b.draws) {
                    oMeshDraw918280(d.rendererThis, d.modelA2, d.pos3, d.rotDeg, d.scale, d.a6, d.a7);
                }
            }
            b.draws.clear();
        }
    }

    PumpNetworkIfSlowFrame();
    return res;
}

int __fastcall hkDeferredOpaque(void* self, void*, void* a2) {
    ScopedPhaseTimer timer(g_phaseCounters.defOpCycles);
    PumpNetworkIfSlowFrame();
    return oDeferredOpaque(self, a2);
}

void __fastcall hkDeferredAlpha(uint32_t a1, uint32_t a2, int a3) {
    ScopedPhaseTimer timer(g_phaseCounters.defAlCycles);
    oDeferredAlpha(a1, a2, a3);
}

int __fastcall hkPlates1(void* self, void*) {
    if (!g_profileCaptureActive) {
        return oPlates1(self);
    }
    const uint64_t start = __rdtsc();
    const int res = oPlates1(self);
    const uint64_t delta = __rdtsc() - start;
    g_phaseCounters.platesCycles += delta;
    g_phaseCounters.plates1Cycles += delta;
    return res;
}

int __fastcall hkPlates2(void* self, void*) {
    if (!g_profileCaptureActive) {
        return oPlates2(self);
    }
    const uint64_t start = __rdtsc();
    const int res = oPlates2(self);
    const uint64_t delta = __rdtsc() - start;
    g_phaseCounters.platesCycles += delta;
    g_phaseCounters.plates2Cycles += delta;
    return res;
}

int __fastcall hkUploadSubmeshBones(uint32_t* self, void*, int a2, int a3, int a4, int a5) {
    ScopedPhaseTimer timer(g_phaseCounters.boneUpCycles);
    if (g_profileCaptureActive) ++g_phaseCounters.boneUpCalls;

    if (!self || !a2 || !a4) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }

    uintptr_t dev = 0;
    t_SetVsConstF setVsConstF = nullptr;
    if (self == g_cachedBoneMgrSelf && g_cachedD3DDev && g_cachedSetVsConstF) {
        dev = g_cachedD3DDev;
        setVsConstF = g_cachedSetVsConstF;
    } else {
        if (!SafeRead::Readable(reinterpret_cast<uintptr_t>(self), sizeof(uintptr_t))) {
            return oUploadSubmeshBones(self, a2, a3, a4, a5);
        }
        dev = *reinterpret_cast<const uintptr_t*>(self);
        if (!dev || !SafeRead::Readable(dev, sizeof(uintptr_t))) {
            return oUploadSubmeshBones(self, a2, a3, a4, a5);
        }
        const uintptr_t devVtable = *reinterpret_cast<const uintptr_t*>(dev);
        if (!devVtable || !SafeRead::Readable(devVtable + 376u, sizeof(uintptr_t))) {
            return oUploadSubmeshBones(self, a2, a3, a4, a5);
        }
        setVsConstF = *reinterpret_cast<const t_SetVsConstF*>(devVtable + 376u);
        if (!setVsConstF) {
            return oUploadSubmeshBones(self, a2, a3, a4, a5);
        }
        g_cachedBoneMgrSelf = self;
        g_cachedD3DDev = dev;
        g_cachedSetVsConstF = setVsConstF;
        g_cachedCrowdHandle = Synaptix::Client::Renderer::ResolveBridgeDirectCrowdHandle(
            reinterpret_cast<IDirect3DDevice9*>(dev));
    }

    const uintptr_t modelAddr = static_cast<uintptr_t>(a2);
    const bool alreadyValidated = IsModelValidatedThisFrame(modelAddr);
    if (!alreadyValidated && !SafeRead::Readable(modelAddr + 536u, sizeof(uint32_t))) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }
    const uint32_t v6 = *reinterpret_cast<const uint32_t*>(modelAddr + 536u);
    if (!v6) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }
    const uint32_t subIdx = static_cast<uint32_t>(a3);
    const uintptr_t v8 = static_cast<uintptr_t>(v6) + 5803u * subIdx;
    if (!alreadyValidated &&
        (!SafeRead::Readable(v8 + 522u, sizeof(uint32_t)) ||
         !SafeRead::Readable(static_cast<uintptr_t>(a4), 64u) ||
         (a5 != 0 && !SafeRead::Readable(static_cast<uintptr_t>(a5), 64u)))) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }

    const uint32_t boneCount = *reinterpret_cast<const uint32_t*>(v8 + 522u);
    if (boneCount > 39u) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }

    const auto* matA4 = reinterpret_cast<const float*>(static_cast<uintptr_t>(a4));
    const auto* matA5 = a5 ? reinterpret_cast<const float*>(static_cast<uintptr_t>(a5)) : nullptr;
    if (matA5 && g_profileCaptureActive) ++g_diagMatA5Hits;

    if (g_p5v2CaptureActive) {
        if (g_p5v2CaptureUploadCount < kMaxP5v2SubDraws) {
            P5v2BoneUploadRec& rec = g_p5v2CaptureUploads[g_p5v2CaptureUploadCount++];
            rec.subIdx = subIdx;
            rec.boneCount = boneCount;
            rec.hasMatA5 = (matA5 != nullptr);
            std::memcpy(rec.matA4, matA4, 64u);
        } else {
            g_p5v2CaptureOverflow = true;
        }
    }

    alignas(16) float batch[39u * 16u];
    const __m128 b0 = _mm_loadu_ps(matA4 + 0);
    const __m128 b1 = _mm_loadu_ps(matA4 + 4);
    const __m128 b2 = _mm_loadu_ps(matA4 + 8);
    const __m128 b3 = _mm_loadu_ps(matA4 + 12);

    if (boneCount > 0u) {
        void** overrideSlotArr = nullptr;
        if (g_activeBoneOverrideCount > 0u && boneCount <= kAosBoneMaxPerEntry) {
            for (uint32_t oi = g_activeBoneOverrideCount; oi > 0u; --oi) {
                const ActiveBoneOverride& ov = g_activeBoneOverrides[oi - 1u];
                if (ov.modelAddr == modelAddr && subIdx < ov.cap) {
                    overrideSlotArr = ov.slotArr;
                    break;
                }
            }
        }
        const float* contiguousBones = nullptr;
        if (overrideSlotArr) {
            contiguousBones = LookupAosBoneArena(reinterpret_cast<uintptr_t>(overrideSlotArr), subIdx, boneCount);
        } else {
            if (!alreadyValidated && !SafeRead::Readable(v8 + 646u, static_cast<size_t>(boneCount) * 64u)) {
                return oUploadSubmeshBones(self, a2, a3, a4, a5);
            }
            contiguousBones = reinterpret_cast<const float*>(v8 + 646u);
        }
        if (!alreadyValidated) MarkModelValidatedThisFrame(modelAddr);

        const uint32_t vec4Count = boneCount * 4u;
        uint32_t directOff = 0u;
        float* const directDst = g_cachedCrowdHandle
                                     ? Synaptix::Client::Renderer::AcquireBridgeDirectCrowdBonePtr(
                                           g_cachedCrowdHandle, vec4Count, &directOff)
                                     : nullptr;
        float* const dstBuf = directDst ? directDst : batch;

        if (overrideSlotArr && !contiguousBones) {
            const size_t subOff = static_cast<size_t>(subIdx) * 64u;
            if (!matA5) {
                for (uint32_t j = 0; j < boneCount; ++j) {
                    const auto* srcBone = reinterpret_cast<const float*>(static_cast<const uint8_t*>(overrideSlotArr[j]) + subOff);
                    MulMat4HoistedSSE2(dstBuf + static_cast<size_t>(j) * 16u, srcBone, b0, b1, b2, b3);
                }
            } else {
                for (uint32_t j = 0; j < boneCount; ++j) {
                    const auto* srcBone = reinterpret_cast<const float*>(static_cast<const uint8_t*>(overrideSlotArr[j]) + subOff);
                    float* dstBone = dstBuf + static_cast<size_t>(j) * 16u;
                    MulMat4HoistedSSE2(dstBone, srcBone, b0, b1, b2, b3);
                    OverrideRow3WithA5SSE2(dstBone, srcBone, matA5);
                }
            }
        } else {
            if (!matA5) {
                for (uint32_t j = 0; j < boneCount; ++j) {
                    MulMat4HoistedSSE2(dstBuf + static_cast<size_t>(j) * 16u,
                                       contiguousBones + static_cast<size_t>(j) * 16u,
                                       b0, b1, b2, b3);
                }
            } else {
                for (uint32_t j = 0; j < boneCount; ++j) {
                    const float* srcBone = contiguousBones + static_cast<size_t>(j) * 16u;
                    float* dstBone = dstBuf + static_cast<size_t>(j) * 16u;
                    MulMat4HoistedSSE2(dstBone, srcBone, b0, b1, b2, b3);
                    OverrideRow3WithA5SSE2(dstBone, srcBone, matA5);
                }
            }
        }

        if (directDst) {
            Synaptix::Client::Renderer::CommitBridgeDirectCrowdBoneForD3D9(g_cachedCrowdHandle, directOff, vec4Count);
            return static_cast<int>(v8);
        }
        setVsConstF(dev, 100, batch, static_cast<int>(vec4Count));
        return static_cast<int>(v8);
    }

    if (!alreadyValidated && !SafeRead::Readable(v8 + 4830u, 64u)) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }
    if (!alreadyValidated) MarkModelValidatedThisFrame(modelAddr);
    const auto* singleBone = reinterpret_cast<const float*>(v8 + 4830u);
    uint32_t directOff = 0u;
    float* const directDst = g_cachedCrowdHandle
                                 ? Synaptix::Client::Renderer::AcquireBridgeDirectCrowdBonePtr(
                                       g_cachedCrowdHandle, 16u, &directOff)
                                 : nullptr;
    float* const dstBuf = directDst ? directDst : batch;
    MulMat4HoistedSSE2(dstBuf, singleBone, b0, b1, b2, b3);
    if (matA5) {
        OverrideRow3WithA5SSE2(dstBuf, singleBone, matA5);
    }
    std::memcpy(dstBuf + 16, dstBuf, 64u);
    std::memcpy(dstBuf + 32, dstBuf, 64u);
    std::memcpy(dstBuf + 48, dstBuf, 64u);
    if (directDst) {
        Synaptix::Client::Renderer::CommitBridgeDirectCrowdBoneForD3D9(g_cachedCrowdHandle, directOff, 16u);
        return S_OK;
    }
    return setVsConstF(dev, 100, batch, 16);
}

struct ScopedDepthTimer {
    bool active = false;
    uint64_t start = 0;
    uint32_t& depthRef;
    uint64_t& dstRef;
    ScopedDepthTimer(uint32_t& depth, uint64_t& dst) : depthRef(depth), dstRef(dst) {
        if (g_profileCaptureActive) {
            if (depthRef == 0u) {
                active = true;
                start = __rdtsc();
            }
            ++depthRef;
        }
    }
    ~ScopedDepthTimer() {
        if (active) {
            dstRef += (__rdtsc() - start);
        }
        if (depthRef > 0u) {
            --depthRef;
        }
    }
};

void __fastcall hkEvalModelBones(float* self, void*, int modelA2) {
    ScopedDepthTimer bonesTimer(g_bonesTimerDepth, g_phaseCounters.bonesCycles);
    // Only skip bone eval for strictly off-screen/unrendered far actors (>35m during 50+ actor wars).
    // Never cache-skip by modelA2 alone: multiple monsters (e.g. Young Flym) share modelA2 and
    // store per-instance animation time in `self`, so skipping frames caused sliding & jumping-in-place.
    if (g_currentActorBoneLodMode == 2u) {
        if (g_profileCaptureActive) ++g_phaseCounters.boneEvalSkip;
        return;
    }
    if (g_profileCaptureActive) ++g_phaseCounters.boneEvalRun;
    oEvalModelBones(self, modelA2);
}

bool ShouldKeepVisibleActorValidated(bool isPriority, bool inFrustum, bool hasDist, float distSq) {
    return g_governor.ShouldRenderActorAtDistance(
        isPriority, inFrustum, hasDist, distSq, g_renderedActorsThisFrame, g_lastFrameActors);
}

int __fastcall hkUpdateActorVisual(void* self, void*, char* actor) {
    ScopedPhaseTimer updVisTimer(g_diagUpdVisCycles);
    if (!actor) {
        return oUpdateActorVisual(self, actor);
    }
    EnsureFrameGlobals();
    uint8_t mode = 0u;
    if (g_lastFrameActors > 35u) {
        const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
        const bool actorOk = IsActorValidatedThisFrame(pAddr) || SafeRead::Readable(pAddr, 588u);
        if (actorOk) {
            MarkActorValidatedThisFrame(pAddr);
            const bool isPriority = IsPriorityActorValidated(actor);
            if (!isPriority) {
                const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(actor);
                const bool has10000 = fnHasFlag && (fnHasFlag(actor, 0x10000) != 0);
                if (has10000) {
                    float distSq = 0.0f;
                    bool stage1Frustum = true;
                    uint8_t s1Flags = 0u;
                    const bool s1Hit = LookupStage1ActorEx(actor, distSq, stage1Frustum, s1Flags);
                    const bool hasDist = s1Hit
                                             ? ((s1Flags & kStage1FlagHasDist) != 0u)
                                             : ComputeActorDistSqValidated(actor, distSq);
                    const bool isPlayerWithBoneBuf = s1Hit
                                                         ? ((s1Flags & kStage1FlagPlayerBone) != 0u)
                                                         : (reinterpret_cast<const int32_t*>(actor)[146] == 0 &&
                                                            SafeRead::Readable(pAddr + 1117u * 4u, 4u) &&
                                                            reinterpret_cast<const uint32_t*>(actor)[1117] != 0u);
                    if (g_profileCaptureActive) {
                        const uint32_t t146 = static_cast<uint32_t>(reinterpret_cast<const int32_t*>(actor)[146]);
                        g_diagActor146Mask |= (t146 < 31u) ? (1u << t146) : (1u << 31u);
                        if (isPlayerWithBoneBuf) g_diagActor1117Seen = 1u;
                    }
                    const bool isNear35m = hasDist && distSq <= kDistSq35m;
                    const bool wasRendered = s1Hit ? ((s1Flags & kStage1FlagWasRendered) != 0u) : WasRenderedLastFrame(actor);
                    const bool inFrustum = s1Hit ? ((s1Flags & kStage1FlagInFrustum) != 0u) : true;
                    const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
                    // Stage F Zero-Visual-Sacrifice: consumes unified kStage1FlagAnimSkip.
                    // Monsters (Young Flym), priority/selected/local actors, <=14m players, and true frustum-entry
                    // (!wasRendered && inFrustum && !prevInFrustum) players run 100% 60Hz for zero pose pop-in.
                    if (g_base && isPlayerWithBoneBuf) {
                        bool earlySkip = false;
                        if (s1Hit) {
                            earlySkip = (s1Flags & kStage1FlagAnimSkip) != 0u;
                        } else if (g_lastFrameActors > 50u && !wasRendered && !inFrustum) {
                            earlySkip = ((phase & 15u) != 0u);
                        } else if (g_lastFrameActors > 100u && wasRendered && hasDist && distSq > kDistSq14m) {
                            if (distSq > kDistSq35m) {
                                earlySkip = ((phase & 3u) != 0u);
                            } else if (distSq > kDistSq22m) {
                                earlySkip = ((phase % 3u) != 0u);
                            } else {
                                earlySkip = ((phase & 1u) != 0u);
                            }
                        }
                        if (earlySkip) {
                            if (!fnHasFlag(actor, 128)) {
                                ScopedPhaseTimer advTimer(g_diagAdvClkCycles);
                                reinterpret_cast<t_AdvanceAnimClock75EE60>(g_base + kRvaAdvanceAnimClock75EE60)(
                                    reinterpret_cast<float*>(actor), -1);
                            }
                            if (g_profileCaptureActive) ++g_phaseCounters.animFullSkip;
                            return 1;
                        }
                    }
                    if (fnHasFlag(actor, 0x20000)) {
                        if (!fnHasFlag(actor, 4096) && (!isNear35m || g_lastFrameActors > 50u)) {
                            mode = 2u;
                        } else if (g_lastFrameActors > 50u && !wasRendered) {
                            if ((phase & 7u) != 0u) {
                                mode = 2u;
                            }
                        } else if (!isNear35m) {
                            if (hasDist && !g_governor.ShouldRenderPlayerFullDetail(distSq) && (phase & 1u) != 0u) {
                                mode = 1u;
                            }
                        }
                    }
                }
            }
        }
    }
    const uint8_t prevMode = g_currentActorBoneLodMode;
    g_currentActorBoneLodMode = mode;
    const int res = oUpdateActorVisual(self, actor);
    g_currentActorBoneLodMode = prevMode;
    return res;
}

void __fastcall hkRenderActor(void* self, void*, float* actor) {
    ScopedPhaseTimer renderActTimer(g_diagRenderActCycles);
    if (!actor) {
        oRenderActor(self, actor);
        return;
    }
    const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
    if (!IsActorValidatedThisFrame(pAddr)) {
        if (!SafeRead::Readable(pAddr, 588u)) {
            oRenderActor(self, actor);
            return;
        }
        MarkActorValidatedThisFrame(pAddr);
    }
    const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(actor);
    if (!fnHasFlag || !fnHasFlag(actor, 0x10000) || !fnHasFlag(actor, 0x20000)) {
        oRenderActor(self, actor);
        return;
    }
    ++g_actorsThisFrame;
    if (g_profileCaptureActive) ++g_phaseCounters.actorsSeen;
    if (!fnHasFlag(actor, 4096)) {
        oRenderActor(self, actor);
        return;
    }
    float distSq = 0.0f;
    bool inFrustum = true;
    uint8_t s1Flags = 0u;
    bool isPriority = false;
    bool hasDist = false;
    if (LookupStage1ActorEx(actor, distSq, inFrustum, s1Flags)) {
        isPriority = (s1Flags & kStage1FlagPriority) != 0u;
        hasDist = (s1Flags & kStage1FlagHasDist) != 0u;
    } else {
        EnsureFrameGlobals();
        isPriority = IsPriorityActorValidated(actor);
        if (!isPriority) {
            hasDist = ComputeActorDistSqValidated(actor, distSq);
            inFrustum = IsActorInFrustumValidated(actor, 25.0f);
        }
    }
    if (!ShouldKeepVisibleActorValidated(isPriority, inFrustum, hasDist, distSq)) {
        return;
    }
    InsertRenderedActor(actor);
    ++g_renderedActorsThisFrame;
    if (g_profileCaptureActive) ++g_phaseCounters.actorsRendered;

    const bool prevInRender = g_inRenderActor;
    const bool prevPriority = g_renderActorPriority;
    const float prevDistSq = g_renderActorDistSq;
    g_inRenderActor = true;
    g_renderActorPriority = isPriority;
    g_renderActorDistSq = distSq;
    g_activeBoneOverrideCount = 0u;
    oRenderActor(self, actor);
    g_activeBoneOverrideCount = 0u;
    g_renderActorDistSq = prevDistSq;
    g_renderActorPriority = prevPriority;
    g_inRenderActor = prevInRender;
}

int __cdecl hkSpineTransform(void* actor) {
    ScopedPhaseTimer spineTimer(g_diagSpineCycles);
    if (g_lastFrameActors > 50u && actor) {
        EnsureFrameGlobals();
        float distSq = 0.0f;
        uint8_t s1Flags = 0u;
        if (LookupStage1ActorEx(actor, distSq, s1Flags)) {
            if ((s1Flags & kStage1FlagPriority) == 0u && (s1Flags & kStage1FlagHasDist) != 0u && distSq > kDistSq24m) {
                return 0;
            }
        } else if (!IsPriorityActorValidated(actor)) {
            if (ComputeActorDistSq(actor, distSq) && distSq > kDistSq24m) {
                return 0;
            }
        }
    }
    return oSpineTransform(actor);
}

bool ShouldDrawSkillEffectSlotImpl(int slotIdx) {
    (void)slotIdx;
    ++g_skillEffectsThisFrame;
    return true;
}

bool __cdecl ShouldDrawSkillEffectSlot(int slotIdx) {
    const bool allow = ShouldDrawSkillEffectSlotImpl(slotIdx);
    if (allow && g_profileCaptureActive) ++g_phaseCounters.skillEffCalls;
    return allow;
}

#if defined(_M_IX86)
__declspec(naked) void hkRenderSkillEffectSlot() {
    __asm {
        push ecx
        push edx
        mov eax, [esp + 12]
        push eax
        call ShouldDrawSkillEffectSlot
        add esp, 4
        test al, al
        pop edx
        pop ecx
        jz cull_effect
        jmp dword ptr [oRenderSkillEffectSlot]
    cull_effect:
        mov eax, 1
        ret
    }
}
#endif

int __fastcall hkDrawPlayerNameplateEntry(char* self, void*) {
    if (!self) {
        return oDrawPlayerNameplateEntry(self);
    }
    if (self != g_plates1PrevalidatedActor) {
        EnsureFrameGlobals();
        const bool isPriority = (g_localPosValid && self == g_localPlayer) || IsSelectedTargetActor(self);
        if (!isPriority && g_lastFrameActors > 30u) {
            const uint32_t maxPlates = (g_lastFrameActors > 80u) ? 20u : 30u;
            if (g_nameplatesThisFrame >= maxPlates) {
                return 1;
            }
            float distSq = 0.0f;
            if (ComputeActorDistSq(self, distSq)) {
                const float maxDistSq = (g_lastFrameActors > 80u) ? kDistSq28m : kDistSq35m;
                if (distSq > maxDistSq) {
                    return 1;
                }
            }
        }
    }
    const bool prevInNameplate = g_inNameplate;
    const bool prevPlateDrew = g_plateDrewThisCall;
    g_inNameplate = true;
    g_plateDrewThisCall = false;
    const int res = oDrawPlayerNameplateEntry(self);
    if (g_plateDrewThisCall) {
        ++g_nameplatesThisFrame;
        if (g_profileCaptureActive) ++g_phaseCounters.platesDrawn;
    }
    g_plateDrewThisCall = prevPlateDrew;
    g_inNameplate = prevInNameplate;
    return res;
}

int CallDrawParticleEmitter(int emitter, int a2, float* matrix4x4, unsigned int a4) {
    ScopedPhaseTimer timer(g_phaseCounters.partDrawCycles);
    if (g_profileCaptureActive) ++g_phaseCounters.partDrawCalls;
    return oDrawParticleEmitter(emitter, a2, matrix4x4, a4);
}

int __cdecl hkDrawParticleEmitter(int emitter, int a2, float* matrix4x4, unsigned int a4) {
    // Zero-Visual-Sacrifice: never frustum-cull particle emitters using matrix4x4+12,
    // which for skill/force emitters can be a local/bone-relative offset rather than world XYZ.
    ++g_particlesThisFrame;
    return CallDrawParticleEmitter(emitter, a2, matrix4x4, a4);
}

int __cdecl hkAzirangRefraction(int emitter) {
    if (g_lastFrameActors <= 30u) {
        return oAzirangRefraction(emitter);
    }
    const uint32_t maxGlobal = g_governor.MaxAzirangRefractions();
    if (maxGlobal == 0u) {
        return 0;
    }
    const uint32_t maxPerEmitter = (g_governor.Tier() != WarVisualTier::Ultra) ? 1u : (g_lastFrameActors > 10u ? 2u : 4u);

    if (g_azirangTotalThisFrame >= maxGlobal) {
        return 0;
    }

    for (uint32_t i = 0; i < g_azirangEmitterCount; ++i) {
        if (g_azirangEmitters[i].emitter == emitter) {
            if (g_azirangEmitters[i].count >= maxPerEmitter) {
                return 0;
            }
            ++g_azirangEmitters[i].count;
            ++g_azirangTotalThisFrame;
            return oAzirangRefraction(emitter);
        }
    }

    if (g_azirangEmitterCount < kMaxTrackedEmitters) {
        g_azirangEmitters[g_azirangEmitterCount++] = {emitter, 1u};
        ++g_azirangTotalThisFrame;
        return oAzirangRefraction(emitter);
    }

    return 0;
}

int __cdecl hkRenderShadows(int detail) {
    ScopedPhaseTimer shadowTimer(g_diagShadowsCycles);
    detail = g_governor.AdjustShadowDetail(detail);
    return oRenderShadows(detail);
}

int __cdecl hkGetDynLightCount() {
    const int count = oGetDynLightCount();
    return g_governor.AdjustDynamicLightCount(count);
}

// ---------- Run 13 Root-Cause Optimizations & Sub-Phase Profilers ----------

inline void Copy64SSE2(void* dst, const void* src) {
    const auto* s = reinterpret_cast<const float*>(src);
    auto* d = reinterpret_cast<float*>(dst);
    const __m128 r0 = _mm_loadu_ps(s + 0);
    const __m128 r1 = _mm_loadu_ps(s + 4);
    const __m128 r2 = _mm_loadu_ps(s + 8);
    const __m128 r3 = _mm_loadu_ps(s + 12);
    _mm_storeu_ps(d + 0, r0);
    _mm_storeu_ps(d + 4, r1);
    _mm_storeu_ps(d + 8, r2);
    _mm_storeu_ps(d + 12, r3);
}

inline void Copy32SSE2(void* dst, const void* src) {
    const auto* s = reinterpret_cast<const float*>(src);
    auto* d = reinterpret_cast<float*>(dst);
    const __m128 r0 = _mm_loadu_ps(s + 0);
    const __m128 r1 = _mm_loadu_ps(s + 4);
    _mm_storeu_ps(d + 0, r0);
    _mm_storeu_ps(d + 4, r1);
}

// ---------- Run 14 O(1) Actor Lookup, Zero-Churn Anim Bind, Raycast Throttle ----------

struct ActorHashSlot {
    int32_t id = 0;
    void* actor = nullptr;
};

constexpr uint32_t kActorBucketCount = 12u;
constexpr uint32_t kActorBucket0Cap = 2048u;
constexpr uint32_t kActorBucketOtherCap = 512u;
constexpr uint32_t kTotalActorHashSlots = kActorBucket0Cap + 11u * kActorBucketOtherCap;
ActorHashSlot g_actorHashSlots[kTotalActorHashSlots]{};

struct ActorBucketMeta {
    const int* mgr = nullptr;
    uintptr_t vecFirst = 0;
    uintptr_t vecLast = 0;
    const void* firstActor = nullptr;
    const void* lastActor = nullptr;
    uint32_t gen = 0;
    uint32_t frame = 0;
    bool built = false;
};
ActorBucketMeta g_actorBucketMeta[kActorBucketCount]{};

inline ActorHashSlot* GetActorBucketSlots(uint32_t bucket, uint32_t& outCap) {
    if (bucket == 0u) {
        outCap = kActorBucket0Cap;
        return g_actorHashSlots;
    }
    outCap = kActorBucketOtherCap;
    return g_actorHashSlots + kActorBucket0Cap + (bucket - 1u) * kActorBucketOtherCap;
}

void* __fastcall hkFindActor512FC0(int* self, void*, uint32_t a2, int a3) {
    if (g_profileCaptureActive) ++g_phaseCounters.findActorCalls;
    // Delegate directly to native oFindActor512FC0: custom bucket hash missed monster/target buckets
    // (495/498 misses returning nullptr), which prevented attack skill/force effects from binding to targets.
    void* res = oFindActor512FC0(self, a2, a3);
    if (res && g_profileCaptureActive) ++g_phaseCounters.findActorHits;
    return res;
}

uint32_t __cdecl hkCleanMagicEff7704E0() {
    // Delegate directly to native magic effect cleanup so active skill/force effects are never prematurely cleared.
    return oCleanMagicEff7704E0();
}

int __fastcall hkShouldSkipVisualEffect77A200(void** self, void*) {
    if (!self) return 1;
    return oShouldSkipVisualEffect77A200(self);
}

int __fastcall hkShouldSkipTargetEffect77A260(void** self, void*) {
    if (!self) return 1;
    return oShouldSkipTargetEffect77A260(self);
}

void __fastcall hkDispatchEffectEvent782070(void* self, void*, uint32_t* src) {
    // Zero-Visual-Sacrifice: never drop combat/skill/force visual effect events.
    oDispatchEffectEvent782070(self, src);
}

void __fastcall hkPlates1Actor515410(void* self, void*, char* actor) {
    if (actor && g_lastFrameActors > 50u) {
        const uint32_t maxPlates = (g_lastFrameActors > 80u) ? 20u : 30u;
        if (g_nameplatesThisFrame >= maxPlates && actor != g_localPlayer) {
            const bool isSelected = IsActorValidatedThisFrame(reinterpret_cast<uintptr_t>(actor))
                                        ? IsSelectedTargetValidated(actor)
                                        : IsSelectedTargetActor(actor);
            if (!isSelected) return;
        }
        float distSq = 0.0f;
        uint8_t s1Flags = 0u;
        if (LookupStage1ActorEx(actor, distSq, s1Flags)) {
            if ((s1Flags & kStage1FlagPriority) == 0u) {
                if (g_nameplatesThisFrame >= 20u ||
                    (s1Flags & kStage1FlagWasRendered) == 0u ||
                    (s1Flags & kStage1FlagInFrustum) == 0u ||
                    ((s1Flags & kStage1FlagHasDist) != 0u && distSq > kDistSq28m)) {
                    return;
                }
            }
        } else {
            const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
            if (IsActorValidatedThisFrame(pAddr) || SafeRead::Readable(pAddr, 588u)) {
                EnsureFrameGlobals();
                if (!IsPriorityActorValidated(actor)) {
                    if (g_nameplatesThisFrame >= 20u || !WasRenderedLastFrame(actor)) return;
                    if (ComputeActorDistSqValidated(actor, distSq) && distSq > kDistSq28m) return;
                }
            }
        }
        const void* prevPreval = g_plates1PrevalidatedActor;
        g_plates1PrevalidatedActor = actor;
        oPlates1Actor515410(self, actor);
        g_plates1PrevalidatedActor = prevPreval;
        return;
    }
    oPlates1Actor515410(self, actor);
}

void __fastcall hkPlates2Actor5157D0(void* self, void*, void* actor) {
    if (actor && g_lastFrameActors > 50u) {
        const uint32_t maxPlates = (g_lastFrameActors > 80u) ? 20u : 30u;
        if ((g_nameplatesThisFrame >= maxPlates || g_plates2ThisFrame >= maxPlates) && actor != g_localPlayer) {
            const bool isSelected = IsActorValidatedThisFrame(reinterpret_cast<uintptr_t>(actor))
                                        ? IsSelectedTargetValidated(actor)
                                        : IsSelectedTargetActor(actor);
            if (!isSelected) return;
        }
        float distSq = 0.0f;
        uint8_t s1Flags = 0u;
        if (LookupStage1ActorEx(actor, distSq, s1Flags)) {
            if ((s1Flags & kStage1FlagPriority) == 0u) {
                if (g_plates2ThisFrame >= 20u ||
                    (s1Flags & kStage1FlagWasRendered) == 0u ||
                    (s1Flags & kStage1FlagInFrustum) == 0u ||
                    ((s1Flags & kStage1FlagHasDist) != 0u && distSq > kDistSq28m)) {
                    return;
                }
                ++g_plates2ThisFrame;
            }
        } else {
            const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
            if (IsActorValidatedThisFrame(pAddr) || SafeRead::Readable(pAddr, 588u)) {
                EnsureFrameGlobals();
                if (!IsPriorityActorValidated(actor)) {
                    if (g_plates2ThisFrame >= 20u || !WasRenderedLastFrame(actor)) return;
                    if (ComputeActorDistSqValidated(actor, distSq) && distSq > kDistSq28m) return;
                    ++g_plates2ThisFrame;
                }
            }
        }
    }
    oPlates2Actor5157D0(self, actor);
}

int __fastcall hkActorVisStep513B50(int* self, void*, char a2, void** a3) {
    if (g_lastFrameActors > 50u && a2 == 0 && a3) {
        void** const iterPtr = reinterpret_cast<void**>(*a3);
        const uintptr_t iterAddr = reinterpret_cast<uintptr_t>(iterPtr);
        bool iterInValidatedRange = false;
        if (iterAddr && g_stage1VecRangeFrame == g_frameCounter) {
            for (uint32_t r = 0; r < g_stage1VecRangeCount; ++r) {
                if (iterAddr >= g_stage1VecRanges[r].first && iterAddr + sizeof(void*) <= g_stage1VecRanges[r].last) {
                    iterInValidatedRange = true;
                    break;
                }
            }
        }
        void* const actor = (iterPtr && (iterInValidatedRange || SafeRead::Readable(iterAddr, sizeof(void*))))
                                ? *iterPtr
                                : nullptr;
        const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
        if (actor && (IsActorValidatedThisFrame(pAddr) || SafeRead::Readable(pAddr, 588u))) {
            MarkActorValidatedThisFrame(pAddr);
            float distSq = 0.0f;
            uint8_t s1Flags = 0u;
            const bool s1Hit = LookupStage1ActorEx(actor, distSq, s1Flags);
            if (!s1Hit) EnsureFrameGlobals();
            const bool isPriority = s1Hit ? ((s1Flags & kStage1FlagPriority) != 0u) : IsPriorityActorValidated(actor);
            if (!isPriority) {
                const bool hasDist = s1Hit ? ((s1Flags & kStage1FlagHasDist) != 0u) : ComputeActorDistSqValidated(actor, distSq);
                const bool stage1Frustum = s1Hit ? ((s1Flags & kStage1FlagInFrustum) != 0u) : true;
                const bool wasRendered = s1Hit ? ((s1Flags & kStage1FlagWasRendered) != 0u) : WasRenderedLastFrame(actor);
                const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
                if (!wasRendered) {
                    const bool prevInFrustum = s1Hit && ((s1Flags & kStage1FlagPrevInFrustum) != 0u);
                    // True frustum entry (!wasRendered && stage1Frustum && !prevInFrustum) stays 100% Frame-0 60Hz!
                    if ((!stage1Frustum || (g_lastFrameActors > 100u && prevInFrustum && distSq > kDistSq14m)) &&
                        hasDist && (g_lastFrameActors > 60u || distSq > kDistSq35m)) {
                        const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(actor);
                        if (fnHasFlag && fnHasFlag(actor, 0x10000) && fnHasFlag(actor, 0x20000) &&
                            fnHasFlag(actor, static_cast<int>(0x80000000u))) {
                            const uint32_t visMask = stage1Frustum
                                                         ? 3u  // 15Hz for persistently unrendered in-frustum
                                                         : ((g_lastFrameActors > 100u)
                                                                ? ((distSq > kDistSq20m) ? 31u : 15u)
                                                                : 7u);
                            if ((phase & visMask) != 0u) {
                                if (g_profileCaptureActive) ++g_phaseCounters.visSkip;
                                return 1;
                            }
                        }
                    }
                } else if (g_lastFrameActors > 100u && stage1Frustum && hasDist && distSq > kDistSq6m) {
                    // Already visible & in-frustum >6m: 30Hz (6-12m), 15Hz (12-28m), 7.5Hz (>28m).
                    // <=6m, frustum entry/exit, and !flag4096 stay 100% 60Hz.
                    const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(actor);
                    if (fnHasFlag && fnHasFlag(actor, 4096)) {
                        const uint32_t visMask = (distSq > kDistSq28m) ? 7u : ((distSq > kDistSq12m) ? 3u : 1u);
                        if ((phase & visMask) != 0u) {
                            if (g_profileCaptureActive) ++g_phaseCounters.visSkip;
                            return 1;
                        }
                    }
                }
            }
        }
    }
    return oActorVisStep513B50(self, a2, a3);
}

int __fastcall hkAnimNeedFull440130(float* self, void*, int a2) {
    if (g_lastFrameActors > 50u && self && a2 == -1 && g_base) {
        float distSq = 0.0f;
        uint8_t s1Flags = 0u;
        const bool s1Hit = LookupStage1ActorEx(self, distSq, s1Flags);
        if (!s1Hit) EnsureFrameGlobals();
        const bool isPriority = s1Hit ? ((s1Flags & kStage1FlagPriority) != 0u)
                                      : ((g_localPosValid && self == g_localPlayer) || IsSelectedTargetActor(self));
        const bool wasRendered = s1Hit ? ((s1Flags & kStage1FlagWasRendered) != 0u) : WasRenderedLastFrame(self);
        // Distant rendered players are already staggered cleanly upstream in hkUpdateActorVisual.
        // Keep only off-screen fallback here so no phase-mismatch can occur.
        if (!isPriority && !wasRendered) {
            const uintptr_t pAddr = reinterpret_cast<uintptr_t>(self);
            const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
            const bool hasBoneBuf = s1Hit ? ((s1Flags & kStage1FlagPlayerBone) != 0u)
                                          : (SafeRead::Readable(pAddr + 1117u * 4u, 4u) &&
                                             reinterpret_cast<const uint32_t*>(self)[1117] != 0u);
            if ((phase & 7u) != 0u && hasBoneBuf) {
                const bool hasFlag128 = s1Hit
                                            ? ([&]() -> bool {
                                                  const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(self);
                                                  return fnHasFlag && (fnHasFlag(self, 128) != 0);
                                              })()
                                            : GetActorFlag(self, 128);
                if (hasFlag128) {
                    return 0;
                }
                reinterpret_cast<t_AdvanceAnimClock75EE60>(g_base + kRvaAdvanceAnimClock75EE60)(self, a2);
                if (g_profileCaptureActive) ++g_phaseCounters.animFullSkip;
                return 0;
            }
        }
    }
    return oAnimNeedFull440130(self, a2);
}

int __fastcall hkActorVisCheck75F490(char* self, void*) {
    if (!self) {
        return 0;
    }
    float distSq = 0.0f;
    bool inFrustum = true;
    uint8_t s1Flags = 0u;
    const bool s1Hit = LookupStage1ActorEx(self, distSq, inFrustum, s1Flags);
    if (!s1Hit) EnsureFrameGlobals();
    const bool isPriority = s1Hit ? ((s1Flags & kStage1FlagPriority) != 0u)
                                  : ((g_localPosValid && self == g_localPlayer) || IsSelectedTargetActor(self));
    const bool hasDist = s1Hit ? ((s1Flags & kStage1FlagHasDist) != 0u)
                               : (!isPriority && ComputeActorDistSq(self, distSq));
    const bool wasRendered = s1Hit ? ((s1Flags & kStage1FlagWasRendered) != 0u) : WasRenderedLastFrame(self);
    const bool isNear35m = hasDist && distSq <= kDistSq35m;
    uint32_t cd = isNear35m ? 0u : 150u;
    if (!isPriority && g_lastFrameActors > 100u) {
        if (!inFrustum) {
            cd = 450u;
        } else if (!hasDist || isNear35m) {
            cd = (hasDist && distSq > kDistSq6m && wasRendered) ? 500u : 250u;
        } else {
            cd = (distSq <= kDistSq65m) ? 500u : 800u;
        }
    } else if (!isPriority && g_lastFrameActors > 60u) {
        if (!hasDist || isNear35m) {
            cd = 120u;
        } else {
            cd = (distSq <= kDistSq65m) ? 300u : 600u;
        }
    } else if (!isPriority && !isNear35m && g_lastFrameActors > 50u && hasDist) {
        cd = (distSq <= kDistSq65m) ? 250u : 500u;
    }
    const uintptr_t addr = reinterpret_cast<uintptr_t>(self);
    const uint32_t visBase = (static_cast<uint32_t>(addr >> 5u) * 2654435761u) & (kVisCheckCacheCap - 1u);
    uint32_t replaceSlot = visBase;
    DWORD oldestMs = 0xFFFFFFFFu;
    if (cd > 0u) {
        for (uint32_t way = 0; way < 4u; ++way) {
            const uint32_t s = (visBase + way) & (kVisCheckCacheCap - 1u);
            const VisCheckCacheEntry& ce = g_visCheckCache[s];
            if (ce.actor == addr) {
                if (g_frameTimeMs >= ce.lastMs && (g_frameTimeMs - ce.lastMs) <= cd) {
                    if (g_profileCaptureActive) ++g_diagVisCacheHits;
                    return 0;
                }
                replaceSlot = s;
                oldestMs = 0u;
                break;
            }
            if (ce.actor == 0u || ce.lastMs < oldestMs) {
                oldestMs = (ce.actor == 0u) ? 0u : ce.lastMs;
                replaceSlot = s;
            }
        }
        if (IsActorValidatedThisFrame(addr) || SafeRead::Readable(addr + 244u, 4u)) {
            const uint32_t lastTime = *reinterpret_cast<const uint32_t*>(addr + 244u);
            if (g_frameTimeMs >= lastTime && (g_frameTimeMs - lastTime) <= cd) {
                return 0;
            }
        }
    }
    bool visFlag4096 = false;
    if (!isPriority && g_lastFrameActors > 100u && wasRendered && hasDist && distSq > kDistSq6m && distSq <= kDistSq12m) {
        if (s1Hit || IsActorValidatedThisFrame(addr) || SafeRead::Readable(addr, 588u)) {
            const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(self);
            visFlag4096 = (fnHasFlag && fnHasFlag(self, 4096) != 0);
        }
    }
    const float crowdLosCutoffSq = (wasRendered && visFlag4096) ? kDistSq6m : kDistSq12m;
    const bool prevSkip = g_inVisCheckSkipLos;
    g_inVisCheckSkipLos = (!isPriority && g_lastFrameActors > 100u && (!inFrustum || (hasDist && distSq > crowdLosCutoffSq))) ||
                          (!isPriority && g_lastFrameActors > 60u && hasDist && distSq > kDistSq20m) ||
                          (!isPriority && g_lastFrameActors > 50u && hasDist && distSq > kDistSq35m);
    const int res = oActorVisCheck75F490(self);
    g_inVisCheckSkipLos = prevSkip;
    g_visCheckCache[replaceSlot].actor = addr;
    g_visCheckCache[replaceSlot].lastMs = g_frameTimeMs;
    return res;
}

uint32_t __fastcall hkActorLosCheck442BF0(void* self, void*) {
    if (self && g_lastFrameActors > 50u) {
        float distSq = 0.0f;
        bool inFrustum = true;
        uint8_t s1Flags = 0u;
        const bool s1Hit = LookupStage1ActorEx(self, distSq, inFrustum, s1Flags);
        if (!s1Hit) EnsureFrameGlobals();
        const bool isPriority = s1Hit ? ((s1Flags & kStage1FlagPriority) != 0u)
                                      : ((g_localPosValid && self == g_localPlayer) || IsSelectedTargetActor(self));
        if (!isPriority) {
            const uintptr_t addr = reinterpret_cast<uintptr_t>(self);
            const bool hasDist = s1Hit ? ((s1Flags & kStage1FlagHasDist) != 0u) : ComputeActorDistSq(self, distSq);
            const bool wasRendered = s1Hit ? ((s1Flags & kStage1FlagWasRendered) != 0u) : WasRenderedLastFrame(self);
            const bool roomOk = s1Hit && ((s1Flags & kStage1FlagRoom4472) != 0u);
            bool visFlag = false;
            if (s1Hit || IsActorValidatedThisFrame(addr) || SafeRead::Readable(addr, 588u)) {
                const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(self);
                visFlag = (fnHasFlag && fnHasFlag(self, 4096) != 0);
            }
            const float losCutoffSq = (g_lastFrameActors > 100u)
                                          ? ((wasRendered && visFlag) ? kDistSq6m : kDistSq12m)
                                          : ((g_lastFrameActors > 60u) ? kDistSq20m : kDistSq32m);
            if ((g_lastFrameActors > 100u && !inFrustum) || (hasDist && distSq > losCutoffSq)) {
                if (roomOk || SafeRead::Readable(addr + 796u, 4u)) {
                    *reinterpret_cast<uint32_t*>(addr + 796u) = 0u;
                }
                if (g_profileCaptureActive) ++g_phaseCounters.losSkip;
                return 0u;
            }
            if ((visFlag || g_lastFrameActors > 100u) && (roomOk || SafeRead::Readable(addr + 800u, 4u))) {
                const uint32_t lastTime = *reinterpret_cast<const uint32_t*>(addr + 800u);
                const uint32_t losCd = visFlag ? 1000u : 250u;
                if (g_frameTimeMs >= lastTime && (g_frameTimeMs - lastTime) < losCd) {
                    if (g_profileCaptureActive) ++g_phaseCounters.losSkip;
                    return 0u;
                }
            }
        }
    }
    return oActorLosCheck442BF0(self);
}

int __cdecl hkRayLos5C3370(char* actor) {
    if (g_inVisCheckSkipLos) {
        if (g_profileCaptureActive) ++g_phaseCounters.losSkip;
        return 0;
    }
    return oRayLos5C3370(actor);
}

template <typename EntryT, size_t N>
uint32_t PickCacheSlot4(const EntryT (&cache)[N], uint32_t baseHash) {
    static_assert((N & (N - 1u)) == 0u, "Cache size must be power of two");
    for (uint32_t p = 0; p < 4u; ++p) {
        const uint32_t slot = (baseHash + p) & (static_cast<uint32_t>(N) - 1u);
        if (!cache[slot].valid) {
            return slot;
        }
    }
    return baseHash & (static_cast<uint32_t>(N) - 1u);
}

struct MatOp {
    uint16_t submeshIdx = 0;
    uint32_t matEntry = 0;
};

constexpr uint32_t kMaxCapturedMatOps = 64u;
constexpr uint32_t kMatOpPoolCapacity = 16384u;
MatOp g_matOpPool[kMatOpPoolCapacity]{};
uint32_t g_matOpPoolUsed = 0;

bool g_matCaptureActive = false;
uintptr_t g_matCaptureSubmeshBase = 0;
uint32_t g_matCaptureSubmeshCount = 0;
MatOp g_matCaptureOps[kMaxCapturedMatOps]{};
uint32_t g_matCaptureOpCount = 0;
bool g_matCaptureOverflow = false;

struct MatNameCacheEntry {
    int model = 0;
    uintptr_t submeshBase = 0;
    uint32_t submeshCount = 0;
    const char* source = nullptr;
    uint32_t opOffset = 0;
    uint16_t opCount = 0;
    bool valid = false;
};

constexpr uint32_t kMatNameCacheSize = 2048u;
MatNameCacheEntry g_matNameCache[kMatNameCacheSize]{};

struct Equip9122A0CacheEntry {
    uint32_t a3 = 0;
    uint32_t a4 = 0;
    int a5 = 0;
    const char* source = nullptr;
    int finalA4 = 9;
    bool hasSource = false;
    bool valid = false;
};

constexpr uint32_t kEquip9122A0CacheSize = 1024u;
Equip9122A0CacheEntry g_equip9122A0Cache[kEquip9122A0CacheSize]{};

int g_last9122A0Model = 0;
int g_last9122A0A1 = 0;
uint32_t g_last9122A0A3 = 0;
uint32_t g_last9122A0A4 = 0;
int g_last9122A0A5 = 0;

bool g_in9122A0FastCall = false;
bool g_capture9122A0Active = false;
bool g_capture9122A0Hit = false;
const char* g_capture9122A0Source = nullptr;
int g_capture9122A0FinalA4 = 9;

struct Equip911D80CacheEntry {
    void* self = nullptr;
    int a4 = 0;
    const char* source = nullptr;
    bool hasSource = false;
    bool valid = false;
};

constexpr uint32_t kEquip911D80CacheSize = 512u;
Equip911D80CacheEntry g_equip911D80Cache[kEquip911D80CacheSize]{};
bool g_capture911D80Active = false;
bool g_capture911D80Hit = false;
const char* g_capture911D80Source = nullptr;

struct EquipGlowCacheEntry {
    uint32_t a2 = 0;
    uint32_t a3 = 0;
    int a4 = 0;
    uint8_t result = 0;
    bool valid = false;
};

constexpr uint32_t kEquipGlowCacheSize = 1024u;
EquipGlowCacheEntry g_equipGlowCache[kEquipGlowCacheSize]{};

struct BoneLinkPair {
    uint16_t submeshIdx = 0;
    uint16_t boneIdx = 0;
};

constexpr uint32_t kBoneLinkPoolCapacity = 16384u;
BoneLinkPair g_boneLinkPool[kBoneLinkPoolCapacity]{};
uint32_t g_boneLinkPoolUsed = 0;

struct BoneLinkCacheEntry {
    const char* a1 = nullptr;
    int a2 = 0;
    int a3 = 0;
    int a4 = 0;
    uint64_t headA1 = 0;
    uint64_t headA3 = 0;
    uint32_t pairOffset = 0;
    uint16_t count = 0;
    bool valid = false;
};

constexpr uint32_t kBoneLinkCacheSize = 1024u;
BoneLinkCacheEntry g_boneLinkCache[kBoneLinkCacheSize]{};

struct BoneNameCacheEntry {
    int model = 0;
    uintptr_t submeshBase = 0;
    uint32_t submeshCount = 0;
    const char* boneName = nullptr;
    int32_t boneIdx = -1;
    bool valid = false;
};

constexpr uint32_t kBoneNameCacheSize = 512u;
BoneNameCacheEntry g_boneNameCache[kBoneNameCacheSize]{};

// Stage G Airtight 3-State ModelMatState[2048]: defers redundant ResetModelMat when an
// identical Equip9122 material immediately follows, with a mandatory draw-time barrier in
// hkMeshDraw918280 guaranteeing 0% +7->+0 glow bleed.
enum class MatState : uint8_t {
    Unknown = 0,
    Clean = 1,
    Equip9122 = 2
};
struct ModelMatStateEntry {
    uintptr_t modelAddr = 0u;
    uintptr_t submeshBase = 0u;
    uint32_t submeshCount = 0u;
    MatState state = MatState::Unknown;
    bool pendingReset = false;
    void* pendingResetMgr = nullptr;
    int lastA1 = 0;
    uint32_t lastA3 = 0u;
    uint32_t lastA4 = 0u;
    int lastA5 = 0;
};
constexpr uint32_t kModelMatStateCap = 2048u;
ModelMatStateEntry g_modelMatState[kModelMatStateCap]{};

void ClearRun13Caches() {
    std::memset(g_matNameCache, 0, sizeof(g_matNameCache));
    g_matOpPoolUsed = 0;
    std::memset(g_equip9122A0Cache, 0, sizeof(g_equip9122A0Cache));
    std::memset(g_equip911D80Cache, 0, sizeof(g_equip911D80Cache));
    std::memset(g_equipGlowCache, 0, sizeof(g_equipGlowCache));
    std::memset(g_boneLinkCache, 0, sizeof(g_boneLinkCache));
    g_boneLinkPoolUsed = 0;
    std::memset(g_boneNameCache, 0, sizeof(g_boneNameCache));
    g_last9122A0Model = 0;
    std::memset(g_actorBucketMeta, 0, sizeof(g_actorBucketMeta));
    std::memset(g_currRenderedSet, 0, sizeof(g_currRenderedSet));
    std::memset(g_prevRenderedSet, 0, sizeof(g_prevRenderedSet));
    std::memset(g_validatedModelSet, 0, sizeof(g_validatedModelSet));
    std::memset(g_validatedActorSet, 0, sizeof(g_validatedActorSet));
    g_validatedFrameGen = 1u;
    std::memset(g_inFrustumSetA, 0, sizeof(g_inFrustumSetA));
    std::memset(g_inFrustumSetB, 0, sizeof(g_inFrustumSetB));
    g_inFrustumPrevGen = 1u;
    g_inFrustumCurrGen = 2u;
    std::memset(g_aosBoneIdx, 0, sizeof(g_aosBoneIdx));
    g_aosBoneArenaUsed = 0u;
    g_aosBoneArenaGen = 1u;
    std::memset(g_modelRigidMaskCache, 0, sizeof(g_modelRigidMaskCache));
    std::memset(g_modelMatState, 0, sizeof(g_modelMatState));
    std::memset(g_resLowerCache, 0, sizeof(g_resLowerCache));
    std::memset(g_resLowerPtrL1, 0, sizeof(g_resLowerPtrL1));
    std::memset(g_boneNameCache908, 0, sizeof(g_boneNameCache908));
    std::memset(g_boneNamePtrL1, 0, sizeof(g_boneNamePtrL1));
    std::memset(g_capturedP5Models, 0, sizeof(g_capturedP5Models));
    std::memset(g_p5v2Templates, 0, sizeof(g_p5v2Templates));
    g_rfsPayloadCache.Clear();
    g_rfsHandlePool.Clear();
    g_rpkIndex.Clear();
}

inline void ApplySubmeshMatFast(int mgrA1, uintptr_t submesh, uintptr_t matEntry, int gradeA4) {
    if (!matEntry) return;
    const uint32_t t1 = *reinterpret_cast<const uint32_t*>(matEntry + 120u);
    const uint32_t t2 = *reinterpret_cast<const uint32_t*>(matEntry + 124u);
    if ((t1 == 0u && *reinterpret_cast<const uint32_t*>(matEntry + 84u) != 0u &&
         *reinterpret_cast<const uint32_t*>(matEntry + 56u) == 0u) ||
        (t2 == 0u && *reinterpret_cast<const uint32_t*>(matEntry + 112u) != 0u &&
         *reinterpret_cast<const uint32_t*>(matEntry + 60u) == 0u)) {
        oApplySubmeshMat(mgrA1, static_cast<int>(submesh), static_cast<int>(matEntry), gradeA4);
        return;
    }
    if (t1 != 0u) {
        *reinterpret_cast<uint32_t*>(submesh + 5115u) = t1;
    }
    if (t2 != 0u) {
        *reinterpret_cast<uint32_t*>(submesh + 5119u) = t2;
    }
    *reinterpret_cast<uint32_t*>(submesh + 5455u) = static_cast<uint32_t>(matEntry);
    if (gradeA4 == 9) {
        const double v18 = static_cast<double>(*reinterpret_cast<const float*>(matEntry + 176u)) - 0.0000001;
        *reinterpret_cast<uint32_t*>(submesh + 5147u) = static_cast<uint32_t>(static_cast<int64_t>(v18 * 4294967295.0));
    } else if (static_cast<uint32_t>(gradeA4) <= 10u) {
        static constexpr uint32_t kGradeLut[11] = {
            0x00000000u, 0x1745D180u, 0x2E8BA300u, 0x45D17480u, 0x5D174600u,
            0x745D1780u, 0x8BA2E900u, 0xA2E8BA80u, 0xBA2E8C00u, 0xD1745D80u, 0xE8BA2F00u
        };
        *reinterpret_cast<uint32_t*>(submesh + 5147u) = kGradeLut[gradeA4];
    } else {
        *reinterpret_cast<uint32_t*>(submesh + 5147u) =
            static_cast<uint32_t>(static_cast<int64_t>(static_cast<double>(gradeA4) * 4294967296.0 * 0.09090909361839294));
    }
}

inline bool AreSubmeshScalarsClean(uintptr_t submeshBase, uint32_t submeshCount) {
    uintptr_t sm = submeshBase;
    for (uint32_t i = 0; i < submeshCount; ++i) {
        if (*reinterpret_cast<const uint32_t*>(sm + 5567u) != 0u ||
            *reinterpret_cast<const float*>(sm + 5131u) != 1.0f ||
            *reinterpret_cast<const int32_t*>(sm + 5123u) != -1 ||
            *reinterpret_cast<const int32_t*>(sm + 5127u) != -1) {
            return false;
        }
        sm += 5803u;
    }
    return true;
}

void ExecuteResetModelMat(void* self, uintptr_t modelAddr) {
    if (!modelAddr) {
        oResetModelMat(self, 0);
        return;
    }
    if (!IsModelValidatedThisFrame(modelAddr)) {
        if (!SafeRead::Readable(modelAddr + 532u, 8u)) {
            oResetModelMat(self, static_cast<int>(modelAddr));
            return;
        }
        MarkModelValidatedThisFrame(modelAddr);
    }
    const uint32_t count = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
    if (count == 0u) {
        return;
    }
    const uintptr_t base = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
    if (!base) {
        oResetModelMat(self, static_cast<int>(modelAddr));
        return;
    }
    const int mgrA1 = static_cast<int>(reinterpret_cast<uintptr_t>(self));
    uintptr_t v4 = base;
    for (uint32_t i = 0; i < count; ++i) {
        *reinterpret_cast<uint32_t*>(v4 + 5567u) = 0u;
        *reinterpret_cast<float*>(v4 + 5131u) = 1.0f;
        *reinterpret_cast<uint32_t*>(v4 + 5115u) = 0u;
        *reinterpret_cast<uint32_t*>(v4 + 5119u) = 0u;
        *reinterpret_cast<int32_t*>(v4 + 5123u) = -1;
        *reinterpret_cast<int32_t*>(v4 + 5127u) = -1;
        ApplySubmeshMatFast(mgrA1, v4, v4 + 5163u, 9);
        v4 += 5803u;
    }
}

inline ModelMatStateEntry* FindModelMatState(uintptr_t modelAddr) {
    if (!modelAddr) return nullptr;
    const uint32_t base = (static_cast<uint32_t>(modelAddr >> 5u) * 2654435761u) & (kModelMatStateCap - 1u);
    for (uint32_t p = 0u; p < 8u; ++p) {
        ModelMatStateEntry& e = g_modelMatState[(base + p) & (kModelMatStateCap - 1u)];
        if (e.modelAddr == modelAddr) return &e;
        if (e.modelAddr == 0u) return nullptr;
    }
    return nullptr;
}

inline ModelMatStateEntry* FindOrAllocModelMatState(uintptr_t modelAddr) {
    if (!modelAddr) return nullptr;
    const uint32_t base = (static_cast<uint32_t>(modelAddr >> 5u) * 2654435761u) & (kModelMatStateCap - 1u);
    for (uint32_t p = 0u; p < 8u; ++p) {
        ModelMatStateEntry& e = g_modelMatState[(base + p) & (kModelMatStateCap - 1u)];
        if (e.modelAddr == modelAddr) return &e;
        if (e.modelAddr == 0u) {
            e = ModelMatStateEntry{};
            e.modelAddr = modelAddr;
            return &e;
        }
    }
    ModelMatStateEntry& evict = g_modelMatState[base];
    if (evict.pendingReset && evict.modelAddr != 0u) {
        ExecuteResetModelMat(evict.pendingResetMgr, evict.modelAddr);
    }
    evict = ModelMatStateEntry{};
    evict.modelAddr = modelAddr;
    return &evict;
}

void __stdcall hkApplySubmeshMat(int a1, int a2, int a3, int a4) {
    if (g_matCaptureActive && a3 != 0) {
        const uintptr_t sm = static_cast<uintptr_t>(a2);
        if (sm >= g_matCaptureSubmeshBase) {
            const uintptr_t diff = sm - g_matCaptureSubmeshBase;
            const uint32_t idx = static_cast<uint32_t>(diff / 5803u);
            if (idx < g_matCaptureSubmeshCount &&
                (g_matCaptureSubmeshBase + static_cast<uintptr_t>(idx) * 5803u) == sm) {
                if (g_matCaptureOpCount < kMaxCapturedMatOps) {
                    g_matCaptureOps[g_matCaptureOpCount++] = {
                        static_cast<uint16_t>(idx),
                        static_cast<uint32_t>(a3)
                    };
                } else {
                    g_matCaptureOverflow = true;
                }
            } else {
                g_matCaptureOverflow = true;
            }
        } else {
            g_matCaptureOverflow = true;
        }
    } else if (!g_in9122A0FastCall) {
        g_last9122A0Model = 0;
    }
    oApplySubmeshMat(a1, a2, a3, a4);
}

void __fastcall hkResetModelMat(void* self, void*, int model) {
    ScopedDepthTimer timer(g_matTimerDepth, g_phaseCounters.matCycles);
    g_last9122A0Model = 0;
    if (!model) {
        oResetModelMat(self, model);
        return;
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(model);
    if (!IsModelValidatedThisFrame(modelAddr)) {
        if (!SafeRead::Readable(modelAddr + 532u, 8u)) {
            oResetModelMat(self, model);
            return;
        }
        MarkModelValidatedThisFrame(modelAddr);
    }
    const uint32_t count = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
    if (count == 0u) {
        return;
    }
    const uintptr_t base = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
    if (!base) {
        oResetModelMat(self, model);
        return;
    }

    ModelMatStateEntry* ms = FindOrAllocModelMatState(modelAddr);
    if (ms && ms->submeshBase == base && ms->submeshCount == count) {
        if (ms->state == MatState::Clean && !ms->pendingReset && AreSubmeshScalarsClean(base, count)) {
            return;
        }
        if (ms->state == MatState::Equip9122 && AreSubmeshScalarsClean(base, count)) {
            ms->pendingReset = true;
            ms->pendingResetMgr = self;
            return;
        }
    }

    ExecuteResetModelMat(self, modelAddr);
    if (ms) {
        ms->submeshBase = base;
        ms->submeshCount = count;
        ms->state = MatState::Clean;
        ms->pendingReset = false;
        ms->pendingResetMgr = nullptr;
    }
}

int __cdecl hkApplyMatByName(int a1, int a2, const char* source, int a4) {
    if (g_capture9122A0Active) {
        g_capture9122A0Hit = true;
        g_capture9122A0Source = source;
        g_capture9122A0FinalA4 = a4;
    }
    if (g_capture911D80Active) {
        g_capture911D80Hit = true;
        g_capture911D80Source = source;
    }
    if (!g_in9122A0FastCall) {
        g_last9122A0Model = 0;
        if (a2 != 0) {
            if (ModelMatStateEntry* ms = FindModelMatState(static_cast<uintptr_t>(a2))) {
                if (ms->pendingReset) {
                    ExecuteResetModelMat(ms->pendingResetMgr, static_cast<uintptr_t>(a2));
                    ms->pendingReset = false;
                    ms->pendingResetMgr = nullptr;
                }
                ms->state = MatState::Unknown;
            }
        }
    }

    ScopedDepthTimer timer(g_matTimerDepth, g_phaseCounters.matCycles);
    if (!a2 || !source) {
        return oApplyMatByName(a1, a2, source, a4);
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(a2);
    if (!IsModelValidatedThisFrame(modelAddr)) {
        if (!SafeRead::Readable(modelAddr + 532u, 8u)) {
            return oApplyMatByName(a1, a2, source, a4);
        }
        MarkModelValidatedThisFrame(modelAddr);
    }
    const uint32_t submeshCount = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
    if (submeshCount == 0u) {
        return 0;
    }
    const uintptr_t submeshBase = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
    if (!submeshBase) {
        return oApplyMatByName(a1, a2, source, a4);
    }

    const uint32_t h = ((static_cast<uint32_t>(a2) >> 4) ^
                        (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(source)) * 2654435761u)) &
                       (kMatNameCacheSize - 1u);
    for (uint32_t p = 0; p < 4u; ++p) {
        const MatNameCacheEntry& e = g_matNameCache[(h + p) & (kMatNameCacheSize - 1u)];
        if (e.valid && e.model == a2 && e.submeshBase == submeshBase &&
            e.submeshCount == submeshCount && e.source == source) {
            if (g_profileCaptureActive) ++g_phaseCounters.matCacheHit;
            for (uint16_t k = 0; k < e.opCount; ++k) {
                const MatOp& op = g_matOpPool[e.opOffset + k];
                ApplySubmeshMatFast(a1, submeshBase + static_cast<uintptr_t>(op.submeshIdx) * 5803u, op.matEntry, a4);
            }
            return 0;
        }
    }

    if (g_profileCaptureActive) ++g_phaseCounters.matCacheMiss;
    if (g_matCaptureActive) {
        return oApplyMatByName(a1, a2, source, a4);
    }

    g_matCaptureActive = true;
    g_matCaptureSubmeshBase = submeshBase;
    g_matCaptureSubmeshCount = submeshCount;
    g_matCaptureOpCount = 0;
    g_matCaptureOverflow = false;
    const int ret = oApplyMatByName(a1, a2, source, a4);
    g_matCaptureActive = false;

    if (!g_matCaptureOverflow) {
        if (g_matOpPoolUsed + g_matCaptureOpCount > kMatOpPoolCapacity) {
            g_matOpPoolUsed = 0;
            std::memset(g_matNameCache, 0, sizeof(g_matNameCache));
        }
        const uint32_t offset = g_matOpPoolUsed;
        for (uint32_t k = 0; k < g_matCaptureOpCount; ++k) {
            g_matOpPool[offset + k] = g_matCaptureOps[k];
        }
        g_matOpPoolUsed += g_matCaptureOpCount;

        MatNameCacheEntry& dst = g_matNameCache[PickCacheSlot4(g_matNameCache, h)];
        dst.model = a2;
        dst.submeshBase = submeshBase;
        dst.submeshCount = submeshCount;
        dst.source = source;
        dst.opOffset = offset;
        dst.opCount = static_cast<uint16_t>(g_matCaptureOpCount);
        dst.valid = true;
    }
    return ret;
}

void __cdecl hkApplyEquipMat9122A0(int a1, int a2, uint32_t a3, uint32_t a4, int a5) {
    ScopedDepthTimer timer(g_matTimerDepth, g_phaseCounters.matCycles);
    if (a4 >= 9u) {
        return;
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(a2);
    ModelMatStateEntry* ms = (a2 != 0) ? FindOrAllocModelMatState(modelAddr) : nullptr;
    uintptr_t curBase = 0u;
    uint32_t curCount = 0u;
    if (a2 != 0 && (IsModelValidatedThisFrame(modelAddr) || SafeRead::Readable(modelAddr + 532u, 8u))) {
        MarkModelValidatedThisFrame(modelAddr);
        curCount = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
        curBase = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
    }

    if (ms && ms->state == MatState::Equip9122 &&
        ms->lastA1 == a1 && ms->lastA3 == a3 && ms->lastA4 == a4 && ms->lastA5 == a5 &&
        curBase != 0u && curCount > 0u && ms->submeshBase == curBase && ms->submeshCount == curCount &&
        AreSubmeshScalarsClean(curBase, curCount)) {
        ms->pendingReset = false;
        ms->pendingResetMgr = nullptr;
        if (g_profileCaptureActive) ++g_phaseCounters.mat9122Dedup;
        return;
    }

    if (ms && ms->pendingReset) {
        ExecuteResetModelMat(ms->pendingResetMgr, modelAddr);
        ms->pendingReset = false;
        ms->pendingResetMgr = nullptr;
        ms->state = MatState::Clean;
    }

    if (a2 != 0 && a2 == g_last9122A0Model && a1 == g_last9122A0A1 &&
        a3 == g_last9122A0A3 && a4 == g_last9122A0A4 && a5 == g_last9122A0A5) {
        if (g_profileCaptureActive) ++g_phaseCounters.mat9122Dedup;
        return;
    }

    const uint32_t h = ((a3 * 2654435761u) ^ (a4 * 0x9E3779B1u) ^ static_cast<uint32_t>(a5 * 0x85EBCA6Bu)) &
                       (kEquip9122A0CacheSize - 1u);
    for (uint32_t p = 0; p < 4u; ++p) {
        const Equip9122A0CacheEntry& e = g_equip9122A0Cache[(h + p) & (kEquip9122A0CacheSize - 1u)];
        if (e.valid && e.a3 == a3 && e.a4 == a4 && e.a5 == a5) {
            if (e.hasSource) {
                g_in9122A0FastCall = true;
                hkApplyMatByName(a1, a2, e.source, e.finalA4);
                g_in9122A0FastCall = false;
            }
            if (ms && curBase != 0u && curCount > 0u) {
                ms->submeshBase = curBase;
                ms->submeshCount = curCount;
                ms->state = MatState::Equip9122;
                ms->pendingReset = false;
                ms->pendingResetMgr = nullptr;
                ms->lastA1 = a1;
                ms->lastA3 = a3;
                ms->lastA4 = a4;
                ms->lastA5 = a5;
            }
            g_last9122A0Model = a2;
            g_last9122A0A1 = a1;
            g_last9122A0A3 = a3;
            g_last9122A0A4 = a4;
            g_last9122A0A5 = a5;
            return;
        }
    }

    g_capture9122A0Active = true;
    g_capture9122A0Hit = false;
    g_capture9122A0Source = nullptr;
    g_capture9122A0FinalA4 = 9;
    g_in9122A0FastCall = true;
    oApplyEquipMat9122A0(a1, a2, a3, a4, a5);
    g_in9122A0FastCall = false;
    g_capture9122A0Active = false;

    Equip9122A0CacheEntry& dst = g_equip9122A0Cache[PickCacheSlot4(g_equip9122A0Cache, h)];
    dst.a3 = a3;
    dst.a4 = a4;
    dst.a5 = a5;
    dst.source = g_capture9122A0Source;
    dst.finalA4 = g_capture9122A0FinalA4;
    dst.hasSource = g_capture9122A0Hit;
    dst.valid = true;

    if (ms && curBase != 0u && curCount > 0u) {
        ms->submeshBase = curBase;
        ms->submeshCount = curCount;
        ms->state = MatState::Equip9122;
        ms->pendingReset = false;
        ms->pendingResetMgr = nullptr;
        ms->lastA1 = a1;
        ms->lastA3 = a3;
        ms->lastA4 = a4;
        ms->lastA5 = a5;
    }
    g_last9122A0Model = a2;
    g_last9122A0A1 = a1;
    g_last9122A0A3 = a3;
    g_last9122A0A4 = a4;
    g_last9122A0A5 = a5;
}

int* __fastcall hkApplyEquipMat911D80(void* self, void*, int a2, int a3, int a4) {
    ScopedDepthTimer timer(g_matTimerDepth, g_phaseCounters.matCycles);
    g_last9122A0Model = 0;
    if (a3 != 0) {
        if (ModelMatStateEntry* ms = FindModelMatState(static_cast<uintptr_t>(a3))) {
            if (ms->pendingReset) {
                ExecuteResetModelMat(ms->pendingResetMgr, static_cast<uintptr_t>(a3));
                ms->pendingReset = false;
                ms->pendingResetMgr = nullptr;
            }
            ms->state = MatState::Unknown;
        }
    }

    const uint32_t h = ((static_cast<uint32_t>(reinterpret_cast<uintptr_t>(self)) >> 3) ^
                        (static_cast<uint32_t>(a4) * 2654435761u)) &
                       (kEquip911D80CacheSize - 1u);
    for (uint32_t p = 0; p < 4u; ++p) {
        const Equip911D80CacheEntry& e = g_equip911D80Cache[(h + p) & (kEquip911D80CacheSize - 1u)];
        if (e.valid && e.self == self && e.a4 == a4) {
            if (e.hasSource) {
                return reinterpret_cast<int*>(hkApplyMatByName(a2, a3, e.source, 9));
            }
            return nullptr;
        }
    }

    g_capture911D80Active = true;
    g_capture911D80Hit = false;
    g_capture911D80Source = nullptr;
    int* res = oApplyEquipMat911D80(self, a2, a3, a4);
    g_capture911D80Active = false;

    Equip911D80CacheEntry& dst = g_equip911D80Cache[PickCacheSlot4(g_equip911D80Cache, h)];
    dst.self = self;
    dst.a4 = a4;
    dst.source = g_capture911D80Source;
    dst.hasSource = g_capture911D80Hit;
    dst.valid = true;
    return res;
}

uint8_t __cdecl hkHasEquipGlow(int a1, uint32_t a2, uint32_t a3, int a4) {
    if (a3 >= 9u) {
        return 0u;
    }
    const uint32_t h = ((a2 * 2654435761u) ^ (a3 * 0x9E3779B1u) ^ static_cast<uint32_t>(a4 * 0x85EBCA6Bu)) &
                       (kEquipGlowCacheSize - 1u);
    for (uint32_t p = 0; p < 4u; ++p) {
        const EquipGlowCacheEntry& e = g_equipGlowCache[(h + p) & (kEquipGlowCacheSize - 1u)];
        if (e.valid && e.a2 == a2 && e.a3 == a3 && e.a4 == a4) {
            return e.result;
        }
    }
    const uint8_t r = oHasEquipGlow(a1, a2, a3, a4);
    g_equipGlowCache[PickCacheSlot4(g_equipGlowCache, h)] = {a2, a3, a4, r, true};
    return r;
}

int __cdecl hkLinkModelBones(const char* a1, int a2, int a3, int a4) {
    ScopedPhaseTimer linkTimer(g_diagLinkBonesCycles);
    if (a4 <= 0 || a2 <= 0 || !a1 || !a3) {
        return 0;
    }
    const uintptr_t pA1 = reinterpret_cast<uintptr_t>(a1);
    const uintptr_t pA3 = static_cast<uintptr_t>(a3);
    if (!IsModelValidatedThisFrame(pA1)) {
        if (!SafeRead::Readable(pA1, 8u)) return oLinkModelBones(a1, a2, a3, a4);
        MarkModelValidatedThisFrame(pA1);
    }
    if (pA3 != pA1 && !IsModelValidatedThisFrame(pA3)) {
        if (!SafeRead::Readable(pA3, 8u)) return oLinkModelBones(a1, a2, a3, a4);
        MarkModelValidatedThisFrame(pA3);
    }
    const uint64_t headA1 = *reinterpret_cast<const uint64_t*>(pA1);
    const uint64_t headA3 = *reinterpret_cast<const uint64_t*>(pA3);
    const uint32_t h = ((static_cast<uint32_t>(pA1) >> 4) ^ (static_cast<uint32_t>(pA3) * 2654435761u)) &
                       (kBoneLinkCacheSize - 1u);
    for (uint32_t p = 0; p < 4u; ++p) {
        const BoneLinkCacheEntry& e = g_boneLinkCache[(h + p) & (kBoneLinkCacheSize - 1u)];
        if (e.valid && e.a1 == a1 && e.a2 == a2 && e.a3 == a3 && e.a4 == a4 &&
            e.headA1 == headA1 && e.headA3 == headA3) {
            int linked = 0;
            for (uint16_t k = 0; k < e.count; ++k) {
                const BoneLinkPair& pair = g_boneLinkPool[e.pairOffset + k];
                const uintptr_t sm = pA3 + 5803u * static_cast<uint32_t>(pair.submeshIdx);
                if (*reinterpret_cast<const uint32_t*>(sm + 5495u) != 0u) {
                    *reinterpret_cast<uintptr_t*>(sm + 518u) = pA1 + 5803u * static_cast<uint32_t>(pair.boneIdx);
                    *reinterpret_cast<uint8_t*>(sm + 512u) = 1u;
                    if (pA1 != pA3) {
                        *reinterpret_cast<uint32_t*>(sm + 5495u) = 1u;
                    }
                    ++linked;
                }
            }
            return linked;
        }
    }

    constexpr uint32_t kMaxCachedBonePairs = 64u;
    BoneLinkPair pairs[kMaxCachedBonePairs]{};
    uint32_t pairCount = 0;
    bool overflow = false;
    int linked = 0;
    for (int j = 0; j < a4; ++j) {
        const uintptr_t sm = pA3 + 5803u * static_cast<uint32_t>(j);
        if (*reinterpret_cast<const uint32_t*>(sm + 5495u) != 0u) {
            const char* parentName = reinterpret_cast<const char*>(sm + 256u);
            for (int v6 = 0; v6 < a2; ++v6) {
                const char* candidate = a1 + 5803u * static_cast<uint32_t>(v6);
                if (std::strcmp(parentName, candidate) == 0) {
                    *reinterpret_cast<uintptr_t*>(sm + 518u) = reinterpret_cast<uintptr_t>(candidate);
                    *reinterpret_cast<uint8_t*>(sm + 512u) = 1u;
                    if (pA1 != pA3) {
                        *reinterpret_cast<uint32_t*>(sm + 5495u) = 1u;
                    }
                    if (pairCount < kMaxCachedBonePairs) {
                        pairs[pairCount++] = {static_cast<uint16_t>(j), static_cast<uint16_t>(v6)};
                    } else {
                        overflow = true;
                    }
                    ++linked;
                    break;
                }
            }
        }
    }

    if (!overflow) {
        if (g_boneLinkPoolUsed + pairCount > kBoneLinkPoolCapacity) {
            g_boneLinkPoolUsed = 0;
            std::memset(g_boneLinkCache, 0, sizeof(g_boneLinkCache));
        }
        const uint32_t offset = g_boneLinkPoolUsed;
        for (uint32_t k = 0; k < pairCount; ++k) {
            g_boneLinkPool[offset + k] = pairs[k];
        }
        g_boneLinkPoolUsed += pairCount;

        BoneLinkCacheEntry& dst = g_boneLinkCache[PickCacheSlot4(g_boneLinkCache, h)];
        dst.a1 = a1;
        dst.a2 = a2;
        dst.a3 = a3;
        dst.a4 = a4;
        dst.headA1 = headA1;
        dst.headA3 = headA3;
        dst.pairOffset = offset;
        dst.count = static_cast<uint16_t>(pairCount);
        dst.valid = true;
    }
    return linked;
}

int __stdcall hkSetBoneOverrideMat(const char* boneName, int modelA2, Mat4ByVal mat) {
    ScopedPhaseTimer ovrTimer(g_diagBoneOvrCycles);
    if (!boneName || !modelA2) {
        return oSetBoneOverrideMat(boneName, modelA2, mat);
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(modelA2);
    if (!IsModelValidatedThisFrame(modelAddr)) {
        if (!SafeRead::Readable(modelAddr + 532u, 8u)) {
            return oSetBoneOverrideMat(boneName, modelA2, mat);
        }
        MarkModelValidatedThisFrame(modelAddr);
    }
    const uint32_t count = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
    const uintptr_t base = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
    if (count == 0u) {
        return static_cast<int>(base);
    }
    if (!base) {
        return oSetBoneOverrideMat(boneName, modelA2, mat);
    }

    const uint32_t h = ((static_cast<uint32_t>(modelA2) >> 4) ^
                        (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(boneName)) * 2654435761u)) &
                       (kBoneNameCacheSize - 1u);
    for (uint32_t p = 0; p < 4u; ++p) {
        const BoneNameCacheEntry& e = g_boneNameCache[(h + p) & (kBoneNameCacheSize - 1u)];
        if (e.valid && e.model == modelA2 && e.submeshBase == base &&
            e.submeshCount == count && e.boneName == boneName) {
            if (e.boneIdx < 0) {
                return 1;
            }
            const uintptr_t sm = base + 5803u * static_cast<uint32_t>(e.boneIdx);
            if (std::strcmp(reinterpret_cast<const char*>(sm), boneName) == 0) {
                Copy64SSE2(reinterpret_cast<void*>(sm + 5503u), mat.d);
                *reinterpret_cast<uint32_t*>(sm + 5499u) = 1u;
                return static_cast<int>(sm);
            }
            break;
        }
    }

    const uint32_t targetSlot = PickCacheSlot4(g_boneNameCache, h);
    uintptr_t sm = base;
    for (uint32_t i = 0; i < count; ++i) {
        if (std::strcmp(reinterpret_cast<const char*>(sm), boneName) == 0) {
            g_boneNameCache[targetSlot] = {modelA2, base, count, boneName, static_cast<int32_t>(i), true};
            Copy64SSE2(reinterpret_cast<void*>(sm + 5503u), mat.d);
            *reinterpret_cast<uint32_t*>(sm + 5499u) = 1u;
            return static_cast<int>(sm);
        }
        sm += 5803u;
    }

    g_boneNameCache[targetSlot] = {modelA2, base, count, boneName, -1, true};
    return 1;
}

int __fastcall hkPlayerBoneCopy(void** self, void*, int a2, int a3, int a4) {
    ScopedPhaseTimer timer(g_phaseCounters.boneCopyCycles);
    if (!a3 || !self) {
        return 0;
    }
    if (a4 != 0 && g_currentActorBoneLodMode == 2u) {
        return 1;
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(a3);
    if (!IsModelValidatedThisFrame(modelAddr)) {
        if (!SafeRead::Readable(modelAddr + 532u, 8u)) {
            return oPlayerBoneCopy(self, a2, a3, a4);
        }
        MarkModelValidatedThisFrame(modelAddr);
    }
    const uint32_t submeshCount = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
    const uintptr_t cap = reinterpret_cast<uintptr_t>(self[a2 + 1117]);
    if (a4 != 0 && cap < submeshCount) {
        return oPlayerBoneCopy(self, a2, a3, a4);
    }
    const uintptr_t submeshBase = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
    if (submeshCount > 0u && !submeshBase) {
        return oPlayerBoneCopy(self, a2, a3, a4);
    }

    void** const slotArr = &self[30 * a2 + 517];
    if (submeshCount > 0u && !slotArr[0]) {
        return oPlayerBoneCopy(self, a2, a3, a4);
    }

    // Stage G Zero-Copy Restore Fusion + 32-bit _BitScanForward Rigid-Submesh Bitmask Cache:
    // restores only rigid submeshes (zero 5,803-byte stride walks on skinned-only models) and
    // publishes skinned submeshes in g_activeBoneOverrides[16].
    if (a4 == 0 && g_inRenderActor && submeshCount <= cap && g_activeBoneOverrideCount < kMaxActiveBoneOverrides) {
        bool allValid = true;
        if (submeshCount <= 64u) {
            const uint32_t mh = (static_cast<uint32_t>(modelAddr >> 5u) * 2654435761u) & (kModelRigidMaskCap - 1u);
            const ModelRigidMaskEntry* hit = nullptr;
            for (uint32_t p = 0u; p < 4u; ++p) {
                const ModelRigidMaskEntry& e = g_modelRigidMaskCache[(mh + p) & (kModelRigidMaskCap - 1u)];
                if (e.valid && e.modelAddr == modelAddr && e.submeshBase == submeshBase && e.submeshCount == submeshCount) {
                    hit = &e;
                    break;
                }
            }
            if (hit) {
                allValid = hit->allValid;
                if (allValid) {
                    unsigned long bit = 0;
                    uint32_t mLo = hit->rigidMaskLo;
                    while (_BitScanForward(&bit, static_cast<unsigned long>(mLo))) {
                        mLo &= (mLo - 1u);
                        const uintptr_t v9 = submeshBase + 5803u * static_cast<uintptr_t>(bit);
                        Copy64SSE2(reinterpret_cast<void*>(v9 + 4830u),
                                   static_cast<const uint8_t*>(slotArr[0]) + 64u * bit);
                    }
                    uint32_t mHi = hit->rigidMaskHi;
                    while (_BitScanForward(&bit, static_cast<unsigned long>(mHi))) {
                        mHi &= (mHi - 1u);
                        const uint32_t j = static_cast<uint32_t>(bit) + 32u;
                        const uintptr_t v9 = submeshBase + 5803u * static_cast<uintptr_t>(j);
                        Copy64SSE2(reinterpret_cast<void*>(v9 + 4830u),
                                   static_cast<const uint8_t*>(slotArr[0]) + 64u * j);
                    }
                }
            } else {
                uint32_t maskLo = 0u;
                uint32_t maskHi = 0u;
                uintptr_t v9 = submeshBase;
                for (uint32_t j = 0; j < submeshCount; ++j) {
                    const uint32_t boneCount = *reinterpret_cast<const uint32_t*>(v9 + 522u);
                    if (boneCount > 30u) {
                        allValid = false;
                        break;
                    }
                    if (boneCount == 0u) {
                        if (j < 32u) {
                            maskLo |= (1u << j);
                        } else {
                            maskHi |= (1u << (j - 32u));
                        }
                        Copy64SSE2(reinterpret_cast<void*>(v9 + 4830u),
                                   static_cast<const uint8_t*>(slotArr[0]) + 64u * j);
                    }
                    v9 += 5803u;
                }
                ModelRigidMaskEntry& dst = g_modelRigidMaskCache[PickCacheSlot4(g_modelRigidMaskCache, mh)];
                dst.modelAddr = modelAddr;
                dst.submeshBase = submeshBase;
                dst.submeshCount = submeshCount;
                dst.rigidMaskLo = maskLo;
                dst.rigidMaskHi = maskHi;
                dst.allValid = allValid;
                dst.valid = true;
            }
        } else {
            uintptr_t v9 = submeshBase;
            for (uint32_t j = 0; j < submeshCount; ++j) {
                const uint32_t boneCount = *reinterpret_cast<const uint32_t*>(v9 + 522u);
                if (boneCount > 30u) {
                    allValid = false;
                    break;
                }
                if (boneCount == 0u) {
                    Copy64SSE2(reinterpret_cast<void*>(v9 + 4830u),
                               static_cast<const uint8_t*>(slotArr[0]) + 64u * j);
                }
                v9 += 5803u;
            }
        }
        if (allValid) {
            bool updated = false;
            for (uint32_t oi = 0; oi < g_activeBoneOverrideCount; ++oi) {
                if (g_activeBoneOverrides[oi].modelAddr == modelAddr) {
                    g_activeBoneOverrides[oi] = {modelAddr, cap, slotArr};
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                g_activeBoneOverrides[g_activeBoneOverrideCount++] = {modelAddr, cap, slotArr};
            }
            return 1;
        }
    }
    if (a4 != 0 && g_activeBoneOverrideCount > 0u) {
        for (uint32_t oi = 0; oi < g_activeBoneOverrideCount; ++oi) {
            if (g_activeBoneOverrides[oi].modelAddr == modelAddr) {
                g_activeBoneOverrides[oi].modelAddr = 0;
            }
        }
    }
    // CRITICAL throttled-bot invariant: only skip slotArr[k] writes when g_currentActorBoneLodMode == 0
    // AND WasRenderedLastFrame(self); otherwise write-through to both bump arena and slotArr[k] so
    // 3.75 Hz throttled bots never T-pose on skipped frames.
    // Stage G Rev3: Always write-through to slotArr[k] so throttled (>14m) bots never alternate between
    // fresh arena poses and stale slotArr poses across skipped frames (eliminates body jitter).
    const bool arenaOnlyWrite = false;
    uintptr_t v9 = submeshBase;
    for (uint32_t j = 0; j < submeshCount; ++j) {
        if (a4 == 0 && j >= cap) {
            return 0;
        }
        const uint32_t boneCount = *reinterpret_cast<const uint32_t*>(v9 + 522u);
        if (boneCount != 0u) {
            if (boneCount > 30u) {
                return oPlayerBoneCopy(self, a2, a3, a4);
            }
            if (a4 != 0) {
                float* aosDst = AllocAosBoneArena(reinterpret_cast<uintptr_t>(slotArr), j, boneCount);
                if (aosDst) {
                    std::memcpy(aosDst, reinterpret_cast<const void*>(v9 + 646u), static_cast<size_t>(boneCount) * 64u);
                }
                if (!aosDst || !arenaOnlyWrite) {
                    for (uint32_t k = 0; k < boneCount; ++k) {
                        Copy64SSE2(static_cast<uint8_t*>(slotArr[k]) + 64u * j,
                                   reinterpret_cast<const void*>(v9 + 646u + (k << 6)));
                    }
                }
            } else {
                if (const float* aosSrc = LookupAosBoneArena(reinterpret_cast<uintptr_t>(slotArr), j, boneCount)) {
                    std::memcpy(reinterpret_cast<void*>(v9 + 646u), aosSrc, static_cast<size_t>(boneCount) * 64u);
                } else {
                    for (uint32_t k = 0; k < boneCount; ++k) {
                        Copy64SSE2(reinterpret_cast<void*>(v9 + 646u + (k << 6)),
                                   static_cast<const uint8_t*>(slotArr[k]) + 64u * j);
                    }
                }
            }
        } else if (a4 != 0) {
            Copy64SSE2(static_cast<uint8_t*>(slotArr[0]) + 64u * j,
                       reinterpret_cast<const void*>(v9 + 4830u));
        } else {
            Copy64SSE2(reinterpret_cast<void*>(v9 + 4830u),
                       static_cast<const uint8_t*>(slotArr[0]) + 64u * j);
        }
        v9 += 5803u;
    }
    return 1;
}

void __fastcall hkPlayerProcAnim(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.playerProcAnimCycles);
    if (self && g_lastFrameActors > 35u) {
        const uintptr_t selfAddr = reinterpret_cast<uintptr_t>(self);
        if (SafeRead::Readable(selfAddr + 4u, sizeof(uintptr_t))) {
            const void* player = *reinterpret_cast<const void* const*>(selfAddr + 4u);
            if (player) {
                float distSq = 0.0f;
                uint8_t s1Flags = 0u;
                const bool s1Hit = LookupStage1ActorEx(player, distSq, s1Flags);
                if (!s1Hit) EnsureFrameGlobals();
                const bool isPriority = s1Hit ? ((s1Flags & kStage1FlagPriority) != 0u)
                                              : ((g_localPosValid && player == g_localPlayer) || IsSelectedTargetActor(player));
                if (!isPriority) {
                    const uintptr_t pAddr = reinterpret_cast<uintptr_t>(player);
                    const bool hasBoneBuf = s1Hit ? ((s1Flags & kStage1FlagPlayerBone) != 0u)
                                                  : (SafeRead::Readable(pAddr + 1117u * 4u, 4u) &&
                                                     reinterpret_cast<const uint32_t*>(player)[1117] != 0u);
                    if (hasBoneBuf) {
                        const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
                        const bool wasRendered = s1Hit ? ((s1Flags & kStage1FlagWasRendered) != 0u) : WasRenderedLastFrame(player);
                        const bool inFrustum = s1Hit ? ((s1Flags & kStage1FlagInFrustum) != 0u) : true;
                        const bool hasDist = s1Hit ? ((s1Flags & kStage1FlagHasDist) != 0u) : false;
                        if ((s1Hit && (s1Flags & kStage1FlagAnimSkip) != 0u) ||
                            (!s1Hit && g_lastFrameActors > 50u && !wasRendered && !inFrustum && (phase & 7u) != 0u) ||
                            (g_lastFrameActors > 100u && wasRendered && hasDist &&
                             (distSq > kDistSq28m || (distSq > kDistSq22m && (phase & 1u) != 0u)))) {
                            if (g_profileCaptureActive) ++g_phaseCounters.playerAnimSkip;
                            return;
                        }
                    }
                }
            }
        }
    }
    oPlayerProcAnim(self);
}

float* __stdcall hkD3DXMatMulThunk(float* out, const float* a, const float* b) {
    if (!out || !a || !b) {
        return oD3DXMatMulThunk(out, a, b);
    }
    MulMat4SSE2(out, a, b);
    return out;
}

float* __stdcall hkD3DXVec3TransThunk(float* out4, const float* v3, const float* m) {
    if (!out4 || !v3 || !m) {
        return oD3DXVec3TransThunk(out4, v3, m);
    }
    const __m128 vx = _mm_set1_ps(v3[0]);
    const __m128 vy = _mm_set1_ps(v3[1]);
    const __m128 vz = _mm_set1_ps(v3[2]);
    const __m128 m0 = _mm_loadu_ps(m + 0);
    const __m128 m1 = _mm_loadu_ps(m + 4);
    const __m128 m2 = _mm_loadu_ps(m + 8);
    const __m128 m3 = _mm_loadu_ps(m + 12);
    const __m128 res = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(vx, m0), _mm_mul_ps(vy, m1)),
        _mm_add_ps(_mm_mul_ps(vz, m2), m3));
    _mm_storeu_ps(out4, res);
    return out4;
}

float* __fastcall hkPlayerPreAnim(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.playerPreAnimCycles);
    if (self && g_lastFrameActors > 50u) {
        float distSq = 0.0f;
        uint8_t s1Flags = 0u;
        if (LookupStage1ActorEx(self, distSq, s1Flags) &&
            (s1Flags & kStage1FlagAnimSkip) != 0u) {
            return reinterpret_cast<float*>(self);
        }
    }
    return oPlayerPreAnim(self);
}

CapturedP5Model* FindOrAllocCapturedP5(uintptr_t modelAddr) {
    const uint32_t h = (static_cast<uint32_t>(modelAddr >> 5u) * 2654435761u) & (kCapturedP5Cap - 1u);
    for (uint32_t p = 0; p < 16u; ++p) {
        CapturedP5Model& slot = g_capturedP5Models[(h + p) & (kCapturedP5Cap - 1u)];
        if (slot.modelAddr == modelAddr) return &slot;
        if (slot.modelAddr == 0u) {
            slot.modelAddr = modelAddr;
            slot.captured = false;
            slot.eligible = false;
            slot.drawCount = 0u;
            for (uint32_t d = 0; d < kMaxP5SubDraws; ++d) {
                slot.packets[d] = Synaptix::Client::Renderer::BridgeCrowdMeshPacket{};
            }
            return &slot;
        }
    }
    return nullptr;
}

HRESULT APIENTRY hkDrawIndexedPrimitiveP5(IDirect3DDevice9* dev, D3DPRIMITIVETYPE type,
                                          INT baseVtx, UINT minIdx, UINT numVerts,
                                          UINT startIdx, UINT primCount) {
    if (g_capturingP5Target && type == D3DPT_TRIANGLELIST && primCount > 0u && dev) {
        CapturedP5Model* cap = g_capturingP5Target;
        const uint32_t idx = cap->drawCount++;
        if (idx < kMaxP5SubDraws) {
            Synaptix::Client::Renderer::BridgeCrowdMeshPacket& pkt = cap->packets[idx];
            pkt = Synaptix::Client::Renderer::BridgeCrowdMeshPacket{};
            pkt.baseVertexIndex = baseVtx;
            pkt.startIndex = startIdx;
            pkt.primCount = primCount;
            dev->GetStreamSource(0, &pkt.vertexBuffer, &pkt.vertexOffset, &pkt.vertexStride);
            dev->GetIndices(&pkt.indexBuffer);
            dev->GetFVF(&pkt.fvf);
            dev->GetVertexDeclaration(&pkt.vertexDecl);
            for (UINT s = 0; s < 4u; ++s) {
                dev->GetTexture(s, &pkt.textures[s]);
            }
            DWORD ab = 0, at = 0, aref = 0;
            dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab);
            dev->GetRenderState(D3DRS_ALPHATESTENABLE, &at);
            dev->GetRenderState(D3DRS_ALPHAREF, &aref);
            pkt.alphaBlend = (ab != 0);
            pkt.alphaTest = (at != 0);
            pkt.alphaRef = static_cast<BYTE>(aref & 0xFFu);
            if (pkt.indexBuffer) {
                D3DINDEXBUFFER_DESC desc{};
                if (SUCCEEDED(pkt.indexBuffer->GetDesc(&desc))) {
                    pkt.indexIs32Bit = (desc.Format == D3DFMT_INDEX32);
                }
            }
            const bool hasGeo = (pkt.vertexBuffer != nullptr && pkt.indexBuffer != nullptr);
            if (pkt.vertexBuffer) pkt.vertexBuffer->Release();
            if (pkt.indexBuffer) pkt.indexBuffer->Release();
            if (pkt.vertexDecl) pkt.vertexDecl->Release();
            for (UINT s = 0; s < 4u; ++s) {
                if (pkt.textures[s]) pkt.textures[s]->Release();
            }
            const bool drawOk = hasGeo && !pkt.alphaBlend;
            cap->eligible = (idx == 0u) ? drawOk : (cap->eligible && drawOk);
        } else {
            cap->eligible = false;
        }
    }
    return oDrawIndexedPrimitive(dev, type, baseVtx, minIdx, numVerts, startIdx, primCount);
}

void EnsureP5DipHook(IDirect3DDevice9* dev) {
    if (g_dipHookInstalled || !dev) return;
    void** vtable = *reinterpret_cast<void***>(dev);
    if (vtable && vtable[82]) {
        if (MH_CreateHook(vtable[82], reinterpret_cast<void*>(&hkDrawIndexedPrimitiveP5),
                          reinterpret_cast<void**>(&oDrawIndexedPrimitive)) == MH_OK) {
            MH_EnableHook(vtable[82]);
            g_dipHookInstalled = true;
        }
    }
}

void ComputeActorWorldMatrix(const float* pos3, float rotDeg, float scale, D3DMATRIX& outWorld) {
    const float rad = (180.0f - rotDeg) * 0.01745329238474369f;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    alignas(16) float scaledRot[16]{
        scale * c, scale * s, 0.0f, 0.0f,
        -scale * s, scale * c, 0.0f, 0.0f,
        0.0f, 0.0f, scale, 0.0f,
        pos3[0], pos3[2], pos3[1], 1.0f
    };
    const uintptr_t basisAddr = g_base + kRvaRotMatConst;
    if (g_base && SafeRead::Readable(basisAddr, 64u)) {
        const float* basis = reinterpret_cast<const float*>(basisAddr);
        scaledRot[12] = 0.0f; scaledRot[13] = 0.0f; scaledRot[14] = 0.0f;
        alignas(16) float rotBasis[16]{};
        MulMat4SSE2(rotBasis, scaledRot, basis);
        rotBasis[12] = pos3[0];
        rotBasis[13] = pos3[1];
        rotBasis[14] = pos3[2];
        rotBasis[15] = 1.0f;
        std::memcpy(&outWorld, rotBasis, sizeof(D3DMATRIX));
    } else {
        std::memcpy(&outWorld, scaledRot, sizeof(D3DMATRIX));
    }
}

inline float MaxAbsDiff16(const float* a, const float* b) {
    float maxDiff = 0.0f;
    for (int i = 0; i < 16; ++i) {
        const float d = std::fabs(a[i] - b[i]);
        if (d > maxDiff) maxDiff = d;
    }
    return maxDiff;
}

inline P5v2Template* FindOrAllocP5v2Template(uintptr_t modelAddr, uint64_t matSig, uint32_t curFrame) {
    const uint32_t h = ((static_cast<uint32_t>(modelAddr >> 5u) * 2654435761u) ^
                        static_cast<uint32_t>(matSig ^ (matSig >> 32u))) &
                       (kP5v2TemplateCap - 1u);
    P5v2Template* freeSlot = nullptr;
    for (uint32_t p = 0u; p < 8u; ++p) {
        P5v2Template& slot = g_p5v2Templates[(h + p) & (kP5v2TemplateCap - 1u)];
        if (slot.frame == curFrame && slot.modelAddr == modelAddr && slot.matSig == matSig) {
            return &slot;
        }
        if (!freeSlot && (slot.frame != curFrame || slot.state == 0u)) {
            freeSlot = &slot;
        }
    }
    if (freeSlot) {
        freeSlot->modelAddr = modelAddr;
        freeSlot->matSig = matSig;
        freeSlot->frame = curFrame;
        freeSlot->state = 0u;
        freeSlot->drawCount = 0u;
    }
    return freeSlot;
}

void __fastcall hkMeshDraw918280(void* self, void*, void* a2, float* a3, float a4, float a5, int a6, int a7) {
    ScopedPhaseTimer timer(g_phaseCounters.meshDrawCycles);
    const uintptr_t modelAddr = reinterpret_cast<uintptr_t>(a2);

    // MANDATORY BARRIER: flush any deferred ResetModelMat before drawing or P5-v2 hashing
    // so +7->+0 unenchanted armor transitions have 0% glow bleed.
    if (modelAddr != 0u) {
        if (ModelMatStateEntry* ms = FindModelMatState(modelAddr)) {
            if (ms->pendingReset) {
                ExecuteResetModelMat(ms->pendingResetMgr, modelAddr);
                ms->state = MatState::Clean;
                ms->pendingReset = false;
                ms->pendingResetMgr = nullptr;
            }
        }
    }

    if (!g_cachedCrowdHandle && Hooks::D3D::IsD3D11Active() && Hooks::D3D::g_pd3dDevice) {
        g_cachedCrowdHandle = Synaptix::Client::Renderer::ResolveBridgeDirectCrowdHandle(Hooks::D3D::g_pd3dDevice);
    }

    // Stage G Conditional Strict-Invariant P5-v2 (Direct-to-CrowdInstBucket Replay)
    if (g_cachedCrowdHandle && g_inActorDraw && g_inRenderActor && !g_renderActorPriority &&
        !g_p5v2CaptureActive && a2 != nullptr && a3 != nullptr && a6 == 0 && a7 == 0 && g_base) {
        const bool alreadyValidated = IsModelValidatedThisFrame(modelAddr);
        if (alreadyValidated || SafeRead::Readable(modelAddr + 532u, 8u)) {
            const uint32_t subCount = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
            const uintptr_t subBase = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
            if (subCount >= 1u && subCount <= 64u && subBase &&
                (alreadyValidated || SafeRead::Readable(subBase, static_cast<size_t>(subCount) * 5803u))) {
                if (!alreadyValidated) MarkModelValidatedThisFrame(modelAddr);

                uint64_t matSig = 14695981039346656037ull;
                auto mix32 = [&](uint32_t v) {
                    matSig ^= static_cast<uint64_t>(v);
                    matSig *= 1099511628211ull;
                };
                mix32(subCount);
                bool matEligible = true;
                uintptr_t sm = subBase;
                for (uint32_t s = 0u; s < subCount; ++s) {
                    const float alphaF = *reinterpret_cast<const float*>(sm + 5131u);
                    const uint32_t flag5567 = *reinterpret_cast<const uint32_t*>(sm + 5567u);
                    if (alphaF < 0.999f || flag5567 != 0u) {
                        matEligible = false;
                        break;
                    }
                    mix32(*reinterpret_cast<const uint32_t*>(sm + 5115u));
                    mix32(*reinterpret_cast<const uint32_t*>(sm + 5119u));
                    mix32(*reinterpret_cast<const uint32_t*>(sm + 5123u));
                    mix32(*reinterpret_cast<const uint32_t*>(sm + 5127u));
                    mix32(*reinterpret_cast<const uint32_t*>(sm + 5131u));
                    mix32(*reinterpret_cast<const uint32_t*>(sm + 5147u));
                    mix32(*reinterpret_cast<const uint32_t*>(sm + 5455u));
                    mix32(flag5567);
                    sm += 5803u;
                }

                const uint32_t curCrowdEpoch = Synaptix::Client::Renderer::GetBridgeCrowdFlushEpoch(g_cachedCrowdHandle);
                if (matEligible && curCrowdEpoch != 0u) {
                    P5v2Template* tpl = FindOrAllocP5v2Template(modelAddr, matSig, curCrowdEpoch);
                    if (tpl && tpl->state != 3u) {
                        if (tpl->state == 0u || tpl->state == 1u) {
                            Synaptix::Client::Renderer::BridgeCrowdDirectDrawInfo capturedDraws[kMaxP5v2SubDraws]{};
                            uint32_t drawCount = 0u;
                            bool sawFallback = false;
                            g_p5v2CaptureActive = true;
                            g_p5v2CaptureOverflow = false;
                            g_p5v2CaptureUploadCount = 0u;
                            const uint32_t glowBefore = g_glowQueuesThisFrame;

                            Synaptix::Client::Renderer::SetBridgeCrowdCaptureSink(
                                g_cachedCrowdHandle, capturedDraws, kMaxP5v2SubDraws, &drawCount, &sawFallback);
                            oMeshDraw918280(self, a2, a3, a4, a5, a6, a7);
                            Synaptix::Client::Renderer::SetBridgeCrowdCaptureSink(
                                g_cachedCrowdHandle, nullptr, 0u, nullptr, nullptr);

                            g_p5v2CaptureActive = false;
                            const uint32_t glowDelta = g_glowQueuesThisFrame - glowBefore;
                            const uint32_t postCrowdEpoch = Synaptix::Client::Renderer::GetBridgeCrowdFlushEpoch(g_cachedCrowdHandle);

                            bool ok = !sawFallback && !g_p5v2CaptureOverflow && (postCrowdEpoch == curCrowdEpoch) &&
                                      drawCount > 0u && drawCount <= kMaxP5v2SubDraws &&
                                      drawCount == g_p5v2CaptureUploadCount && glowDelta == 0u;
                            if (ok) {
                                D3DMATRIX actorWorld{};
                                ComputeActorWorldMatrix(a3, a4, a5, actorWorld);
                                const float* worldF = reinterpret_cast<const float*>(&actorWorld);
                                for (uint32_t d = 0u; d < drawCount; ++d) {
                                    const auto& cd = capturedDraws[d];
                                    const auto& up = g_p5v2CaptureUploads[d];
                                    if (!cd.accepted || cd.bucketIdx == 0xFFFFFFFFu || up.hasMatA5 ||
                                        up.subIdx >= subCount || up.boneCount > 39u ||
                                        MaxAbsDiff16(up.matA4, worldF) > 1e-4f) {
                                        ok = false;
                                        break;
                                    }
                                }
                            }

                            if (tpl->state == 0u) {
                                if (ok) {
                                    tpl->drawCount = drawCount;
                                    for (uint32_t d = 0u; d < drawCount; ++d) {
                                        tpl->draws[d].subIdx = g_p5v2CaptureUploads[d].subIdx;
                                        tpl->draws[d].boneCount = g_p5v2CaptureUploads[d].boneCount;
                                        tpl->draws[d].bucketIdx = capturedDraws[d].bucketIdx;
                                        tpl->draws[d].baseOffset = capturedDraws[d].baseOffset;
                                        tpl->draws[d].baseHash = capturedDraws[d].baseHash;
                                    }
                                    tpl->state = 1u;
                                } else {
                                    tpl->state = 3u;
                                }
                            } else {
                                // State 1 -> 2 (Actor #2): promote ONLY on bit-for-bit match
                                if (ok && drawCount == tpl->drawCount) {
                                    for (uint32_t d = 0u; d < drawCount; ++d) {
                                        if (capturedDraws[d].bucketIdx != tpl->draws[d].bucketIdx ||
                                            capturedDraws[d].baseHash != tpl->draws[d].baseHash ||
                                            g_p5v2CaptureUploads[d].subIdx != tpl->draws[d].subIdx ||
                                            g_p5v2CaptureUploads[d].boneCount != tpl->draws[d].boneCount) {
                                            ok = false;
                                            break;
                                        }
                                    }
                                } else {
                                    ok = false;
                                }
                                tpl->state = ok ? 2u : 3u;
                            }
                            return;
                        }

                        if (tpl->state == 2u && tpl->drawCount > 0u && tpl->drawCount <= kMaxP5v2SubDraws) {
                            D3DMATRIX actorWorld{};
                            ComputeActorWorldMatrix(a3, a4, a5, actorWorld);
                            const float* matA4 = reinterpret_cast<const float*>(&actorWorld);
                            const __m128 b0 = _mm_loadu_ps(matA4 + 0);
                            const __m128 b1 = _mm_loadu_ps(matA4 + 4);
                            const __m128 b2 = _mm_loadu_ps(matA4 + 8);
                            const __m128 b3 = _mm_loadu_ps(matA4 + 12);

                            void** overrideSlotArr = nullptr;
                            uintptr_t overrideCap = 0u;
                            for (uint32_t oi = g_activeBoneOverrideCount; oi > 0u; --oi) {
                                const ActiveBoneOverride& ov = g_activeBoneOverrides[oi - 1u];
                                if (ov.modelAddr == modelAddr) {
                                    overrideSlotArr = ov.slotArr;
                                    overrideCap = ov.cap;
                                    break;
                                }
                            }

                            uint32_t boneOffsets[kMaxP5v2SubDraws]{};
                            bool allOk = true;
                            for (uint32_t d = 0u; d < tpl->drawCount; ++d) {
                                const P5v2SubDraw& sd = tpl->draws[d];
                                if (sd.subIdx >= subCount) {
                                    allOk = false;
                                    break;
                                }
                                const uintptr_t v8 = subBase + 5803u * static_cast<uintptr_t>(sd.subIdx);
                                const uint32_t boneCount = *reinterpret_cast<const uint32_t*>(v8 + 522u);
                                if (boneCount != sd.boneCount || boneCount > 39u) {
                                    allOk = false;
                                    break;
                                }
                                const uint32_t vec4Count = (boneCount > 0u) ? (boneCount * 4u) : 16u;
                                uint32_t boneOff = 0u;
                                float* const directDst = Synaptix::Client::Renderer::AcquireBridgeDirectCrowdBonePtr(
                                    g_cachedCrowdHandle, vec4Count, &boneOff);
                                if (!directDst) {
                                    allOk = false;
                                    break;
                                }

                                if (boneCount > 0u) {
                                    if (overrideSlotArr && sd.subIdx < overrideCap && boneCount <= kAosBoneMaxPerEntry) {
                                        if (const float* aosSrc = LookupAosBoneArena(
                                                reinterpret_cast<uintptr_t>(overrideSlotArr), sd.subIdx, boneCount)) {
                                            for (uint32_t j = 0u; j < boneCount; ++j) {
                                                MulMat4HoistedSSE2(directDst + static_cast<size_t>(j) * 16u,
                                                                   aosSrc + static_cast<size_t>(j) * 16u,
                                                                   b0, b1, b2, b3);
                                            }
                                        } else {
                                            const size_t subOff = static_cast<size_t>(sd.subIdx) * 64u;
                                            for (uint32_t j = 0u; j < boneCount; ++j) {
                                                const auto* srcBone = reinterpret_cast<const float*>(
                                                    static_cast<const uint8_t*>(overrideSlotArr[j]) + subOff);
                                                MulMat4HoistedSSE2(directDst + static_cast<size_t>(j) * 16u,
                                                                   srcBone, b0, b1, b2, b3);
                                            }
                                        }
                                    } else {
                                        const float* srcBones = reinterpret_cast<const float*>(v8 + 646u);
                                        for (uint32_t j = 0u; j < boneCount; ++j) {
                                            MulMat4HoistedSSE2(directDst + static_cast<size_t>(j) * 16u,
                                                               srcBones + static_cast<size_t>(j) * 16u,
                                                               b0, b1, b2, b3);
                                        }
                                    }
                                } else {
                                    const float* singleBone = reinterpret_cast<const float*>(v8 + 4830u);
                                    MulMat4HoistedSSE2(directDst, singleBone, b0, b1, b2, b3);
                                    std::memcpy(directDst + 16, directDst, 64u);
                                    std::memcpy(directDst + 32, directDst, 64u);
                                    std::memcpy(directDst + 48, directDst, 64u);
                                }
                                boneOffsets[d] = boneOff;
                            }

                            if (allOk) {
                                for (uint32_t d = 0u; d < tpl->drawCount; ++d) {
                                    const P5v2SubDraw& sd = tpl->draws[d];
                                    if (!Synaptix::Client::Renderer::AppendBridgeCrowdDirectInstance(
                                            g_cachedCrowdHandle, sd.bucketIdx, sd.baseOffset, boneOffsets[d])) {
                                        allOk = false;
                                        break;
                                    }
                                }
                                if (allOk) return;
                            }
                        }
                    }
                }
            }
        }
    }

    // Zero-Visual-Sacrifice: keep pass-2 reflective/glow materials intact at all distances.
    oMeshDraw918280(self, a2, a3, a4, a5, a6, a7);
}

void __fastcall hkGlowQueuePush(void* self, void*, void* src) {
    ScopedPhaseTimer timer(g_phaseCounters.glowQueueCycles);
    ++g_glowQueuesThisFrame;
    if (g_profileCaptureActive) ++g_phaseCounters.glowQueueCalls;
    oGlowQueuePush(self, src);
}

BOOL __fastcall hkShouldRenderPart454450(void* self, void*, uint8_t partIdx) {
    return oShouldRenderPart454450(self, partIdx);
}

int* __fastcall hkGlowQueueClear(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.glowQueueCycles);
    return oGlowQueueClear(self);
}

uint32_t __cdecl hkEffSlotUpdate() {
    ScopedPhaseTimer timer(g_phaseCounters.effSlotUpdCycles);
    return oEffSlotUpdate();
}

int __cdecl hkEffProjUpdate() {
    ScopedPhaseTimer timer(g_phaseCounters.effProjUpdCycles);
    return oEffProjUpdate();
}

void __fastcall hkTargetUiRender(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.targetUiCycles);
    oTargetUiRender(self);
}

int __cdecl hkDrawPlayerNameplate(float* screenPos, char* name, int nameColor,
                                  char* title, int titleColor, unsigned int* guildEmblem,
                                  int* guildColors, char* prefix, int rankRace) {
    const bool prevInNameplate = g_inNameplate;
    g_inNameplate = true;
    g_plateDrewThisCall = true;

    int res = 0;
    if (g_nameplatesThisFrame >= 20u) {
        static unsigned int s_noEmblem[2] = {0xFFFFFFFFu, 0u};
        static char s_empty[] = "";
        res = oDrawPlayerNameplate(screenPos, name, nameColor,
                                   s_empty, titleColor, s_noEmblem,
                                   guildColors, s_empty, -1);
    } else {
        res = oDrawPlayerNameplate(screenPos, name, nameColor,
                                   title, titleColor, guildEmblem,
                                   guildColors, prefix, rankRace);
    }

    g_inNameplate = prevInNameplate;
    return res;
}

int __fastcall hkFontDraw(void* self, void*, float* pos, int color, char* text, int flags, float scale) {
    if (g_inNameplate) {
        g_plateDrewThisCall = true;
        if ((flags & 0x20) != 0 && (g_nameplatesThisFrame >= 18u || g_lastFrameActors > 40u)) {
            // Downgrade 9-pass outline (0x20) to 2-pass drop shadow (0x10) for crowd nameplates.
            flags = (flags & ~0x20) | 0x10;
        }
    }
    return oFontDraw(self, pos, color, text, flags, scale);
}

void __cdecl hkActorHitLight(float* actor) {
    ++g_actorLightsThisFrame;
    if (g_lastFrameActors > 45u && g_actorLightsThisFrame > 8u) {
        return;
    }
    oActorHitLight(actor);
}

template <typename FnT>
void InstallHook(uintptr_t base, uintptr_t rva, void* detour, FnT* original) {
    const uintptr_t addr = base + rva;
    if (!SafeRead::Readable(addr, 16)) {
        return;
    }
    if (MH_CreateHook(reinterpret_cast<void*>(addr), detour, reinterpret_cast<void**>(original)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(addr));
    }
}

int __fastcall hkNetPumpWinMain(void* self, void*) {
    g_lastNetMgr = self;
    g_lastNetPumpMs = GetTimeMs();
    return oNetPumpWinMain(self);
}

void __cdecl hkPlaySound(uint32_t* soundId, int loopFlag, float a3, int a4, float* worldPos3) {
    if (g_lastFrameActors > 50u && loopFlag == 0 && soundId != nullptr) {
        EnsureFrameGlobals();
        if (worldPos3 && SafeRead::Readable(reinterpret_cast<uintptr_t>(worldPos3), 12u) &&
            (worldPos3[0] != 0.0f || worldPos3[1] != 0.0f || worldPos3[2] != 0.0f)) {
            float distSq = 0.0f;
            if (ComputeDistSqToLocal(worldPos3, distSq) && distSq > kDistSq35m) {
                return;
            }
        }
        uint32_t key = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(soundId));
        if (SafeRead::Readable(reinterpret_cast<uintptr_t>(soundId), 4u)) {
            key ^= (*soundId * 2654435761u);
        }
        const DWORD now = g_frameTimeMs ? g_frameTimeMs : GetTimeMs();
        const uint32_t slot = (key * 2654435761u) & (kSoundDedupCap - 1u);
        SoundDedupEntry& entry = g_soundDedup[slot];
        if (entry.idHash == key && (now - entry.lastPlayMs) < 50u) {
            return;
        }
        entry.idHash = key;
        entry.lastPlayMs = now;
    }
    oPlaySound(soundId, loopFlag, a3, a4, worldPos3);
}

void __fastcall hkMapTeardown(void* self, void*) {
    SynaptixThreadPool::Get().DrainBarrier(true);
    if (Hooks::D3D::IsD3D11Active() && Hooks::D3D::g_pd3dDevice) {
        Synaptix::Client::Renderer::DrainBridgeCommandRing(Hooks::D3D::g_pd3dDevice);
    }
    ClearRun13Caches();
    oMapTeardown(self);
}

void __fastcall hkFreeAniRecord(void* self, void*) {
    if (g_stage2WorkersRunning.load(std::memory_order_acquire) && self) {
        std::lock_guard<std::mutex> lock(g_deferredAniMutex);
        g_deferredAniFrees.push_back(self);
        return;
    }
    oFreeAniRecord(self);
}

inline bool IsInMainImageRdata(const void* ptr) {
    if (!g_mainRdataResolved && g_base) {
        g_mainRdataResolved = true;
        if (SafeRead::Readable(g_base, sizeof(IMAGE_DOS_HEADER))) {
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base);
            if (dos->e_magic == IMAGE_DOS_SIGNATURE &&
                SafeRead::Readable(g_base + static_cast<uintptr_t>(dos->e_lfanew), sizeof(IMAGE_NT_HEADERS))) {
                const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
                    g_base + static_cast<uintptr_t>(dos->e_lfanew));
                if (nt->Signature == IMAGE_NT_SIGNATURE) {
                    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
                    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
                        if (std::memcmp(sec[i].Name, ".rdata", 6) == 0) {
                            g_mainRdataStart = g_base + sec[i].VirtualAddress;
                            const uint32_t sz = (sec[i].Misc.VirtualSize > sec[i].SizeOfRawData)
                                                    ? sec[i].Misc.VirtualSize
                                                    : sec[i].SizeOfRawData;
                            g_mainRdataEnd = g_mainRdataStart + sz;
                            break;
                        }
                    }
                }
            }
        }
    }
    const uintptr_t p = reinterpret_cast<uintptr_t>(ptr);
    return g_mainRdataStart != 0u && p >= g_mainRdataStart && p < g_mainRdataEnd;
}

char* __fastcall hkResLookupLower(uint32_t* self, void*, char* source) {
    if (!self || !source) return oResLookupLower(self, source);
    const uintptr_t vecBegin = self[2];
    const uintptr_t vecEnd = self[3];
    if (vecBegin == vecEnd) return nullptr;

    const bool isRdata = IsInMainImageRdata(source);
    ResLowerPtrL1Entry* l1 = nullptr;
    if (isRdata) {
        const uint32_t l1Slot = ((static_cast<uint32_t>(reinterpret_cast<uintptr_t>(self) >> 3u)) ^
                                 (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(source)) * 2654435761u)) &
                                (kResLowerPtrL1Cap - 1u);
        l1 = &g_resLowerPtrL1[l1Slot];
        if (l1->mgr == self && l1->ptr == source && l1->vecBegin == vecBegin &&
            l1->vecEnd == vecEnd && l1->mgrGen == g_resLowerMgrGen && l1->result) {
            return l1->result;
        }
    }

    char lower[256]{};
    size_t len = 0;
    const uint32_t h = RfsCache::Fnv1aLowerAscii(source, lower, sizeof(lower), len);
    const uint32_t slot = h & (kResLowerCacheCap - 1u);
    ResLowerCacheEntry& e = g_resLowerCache[slot];
    if (e.valid && e.mgr == self && e.mgrGen == g_resLowerMgrGen &&
        e.vecBegin == vecBegin && e.vecEnd == vecEnd && e.nameHash == h &&
        e.result && SafeRead::Readable(reinterpret_cast<uintptr_t>(e.result + 5), len + 1) &&
        std::strcmp(e.result + 5, lower) == 0) {
        if (l1) {
            *l1 = {self, source, vecBegin, vecEnd, g_resLowerMgrGen, e.result};
        }
        return e.result;
    }

    char* res = oResLookupLower(self, source);
    if (res) {
        e.mgr = self;
        e.vecBegin = vecBegin;
        e.vecEnd = vecEnd;
        e.nameHash = h;
        e.mgrGen = g_resLowerMgrGen;
        e.result = res;
        e.valid = true;
        if (l1) {
            *l1 = {self, source, vecBegin, vecEnd, g_resLowerMgrGen, res};
        }
    }
    return res;
}

char __fastcall hkResRegister(uint32_t* self, void*, char* source) {
    const char res = oResRegister(self, source);
    if (res) {
        ++g_resLowerMgrGen;
    }
    return res;
}

int __fastcall hkBoneNameLookup(uint32_t* self, void*, const char* name) {
    if (!self || !name) return oBoneNameLookup(self, name);
    const uintptr_t vecBegin = self[1];
    const uintptr_t vecEnd = self[2];
    if (vecBegin == vecEnd) return 0;

    const bool isRdata = IsInMainImageRdata(name);
    BoneNamePtrL1Entry* l1 = nullptr;
    if (isRdata) {
        const uint32_t l1Slot = ((static_cast<uint32_t>(reinterpret_cast<uintptr_t>(self) >> 3u)) ^
                                 (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(name)) * 2654435761u)) &
                                (kBoneNamePtrL1Cap - 1u);
        l1 = &g_boneNamePtrL1[l1Slot];
        if (l1->mgr == self && l1->ptr == name && l1->vecBegin == vecBegin &&
            l1->vecEnd == vecEnd && l1->result != 0) {
            return l1->result;
        }
    }

    size_t len = 0;
    const uint32_t h = RfsCache::Fnv1aExactAscii(name, len);
    const uint32_t slot = h & (kBoneNameCache908Cap - 1u);
    BoneNameCache908Entry& e = g_boneNameCache908[slot];
    if (e.valid && e.mgr == self && e.vecBegin == vecBegin && e.vecEnd == vecEnd &&
        e.nameHash == h && e.result != 0 &&
        SafeRead::Readable(static_cast<uintptr_t>(e.result) + 4u, len + 1u) &&
        std::strcmp(reinterpret_cast<const char*>(static_cast<uintptr_t>(e.result) + 4u), name) == 0) {
        if (l1) {
            *l1 = {self, name, vecBegin, vecEnd, e.result};
        }
        return e.result;
    }
    const int res = oBoneNameLookup(self, name);
    if (res) {
        e.mgr = self;
        e.vecBegin = vecBegin;
        e.vecEnd = vecEnd;
        e.nameHash = h;
        e.result = res;
        e.valid = true;
        if (l1) {
            *l1 = {self, name, vecBegin, vecEnd, res};
        }
    }
    return res;
}

inline void EnsureRpkIndexReady(const uint32_t* rpkMgr) {
    if (!rpkMgr || rpkMgr[65] == 0u || rpkMgr[66] == 0u) return;
    g_rpkIndex.RebuildIfNeeded(rpkMgr, rpkMgr[65], reinterpret_cast<const uint8_t*>(rpkMgr[66]));
}

inline bool IsEffectResourcePath(const char* path) {
    if (!path) return false;
    char low[260]{};
    size_t i = 0;
    for (; path[i] && i + 1 < sizeof(low); ++i) {
        char c = path[i];
        low[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    }
    low[i] = '\0';
    return std::strstr(low, "effect") != nullptr ||
           std::strstr(low, ".eff") != nullptr ||
           std::strstr(low, ".spt") != nullptr ||
           std::strstr(low, ".ebs") != nullptr ||
           std::strstr(low, ".eaf") != nullptr ||
           std::strstr(low, ".r3e") != nullptr ||
           std::strstr(low, "magic") != nullptr ||
           std::strstr(low, "force") != nullptr ||
           std::strstr(low, "skill") != nullptr;
}

FILE* __fastcall hkRpkOpen(uint32_t* self, void*, char* str, char* mode) {
    if (IsEffectResourcePath(str)) return oRpkOpen(self, str, mode);
    if (self && str && self[65] > 0u && self[66] != 0u) {
        EnsureRpkIndexReady(self);
        const uint32_t prefixLen = self[64];
        const size_t fullLen = std::strlen(str);
        if (fullLen > prefixLen) {
            char lowerRel[256]{};
            size_t len = 0;
            RfsCache::Fnv1aLowerAscii(str + prefixLen, lowerRel, sizeof(lowerRel), len);
            RfsCache::RpkIndexedEntry found{};
            if (g_rpkIndex.Find(lowerRel, found)) {
                uint8_t* rpkObj = reinterpret_cast<uint8_t*>(self[66]) + static_cast<size_t>(found.rpkIdx) * 276u;
                return oRpkOpenSingle(rpkObj, reinterpret_cast<uint8_t*>(str + prefixLen), mode);
            }
            // Fall back to native oRpkOpen on cache miss so loose effect/SPT/EFF files always load.
        }
    }
    return oRpkOpen(self, str, mode);
}

int __fastcall hkRpkExists(uint32_t* self, void*, char* str) {
    if (IsEffectResourcePath(str)) return oRpkExists(self, str);
    if (self && str && self[65] > 0u && self[66] != 0u) {
        EnsureRpkIndexReady(self);
        const uint32_t prefixLen = self[64];
        const size_t fullLen = std::strlen(str);
        if (fullLen > prefixLen) {
            char lowerRel[256]{};
            size_t len = 0;
            RfsCache::Fnv1aLowerAscii(str + prefixLen, lowerRel, sizeof(lowerRel), len);
            RfsCache::RpkIndexedEntry found{};
            if (g_rpkIndex.Find(lowerRel, found)) return 1;
        }
    }
    return oRpkExists(self, str);
}

int __fastcall hkRpkSize(uint32_t* self, void*, char* str) {
    if (IsEffectResourcePath(str)) return oRpkSize(self, str);
    if (self && str && self[65] > 0u && self[66] != 0u) {
        EnsureRpkIndexReady(self);
        const uint32_t prefixLen = self[64];
        const size_t fullLen = std::strlen(str);
        if (fullLen > prefixLen) {
            char lowerRel[256]{};
            size_t len = 0;
            RfsCache::Fnv1aLowerAscii(str + prefixLen, lowerRel, sizeof(lowerRel), len);
            RfsCache::RpkIndexedEntry found{};
            if (g_rpkIndex.Find(lowerRel, found)) return found.fileSize;
        }
    }
    return oRpkSize(self, str);
}

using t_RfNew = void*(__cdecl*)(size_t);
t_RfNew g_fnRfNew = nullptr;

void ResolveRfNewFrom91EBC0() {
    if (g_fnRfNew || !g_base) return;
    const uintptr_t callSite = g_base + kRvaRfsRead + 0x10Eu;
    if (SafeRead::Readable(callSite, 5u) && *reinterpret_cast<const uint8_t*>(callSite) == 0xE8u) {
        const int32_t rel = *reinterpret_cast<const int32_t*>(callSite + 1u);
        const uintptr_t target = callSite + 5u + static_cast<intptr_t>(rel);
        g_fnRfNew = reinterpret_cast<t_RfNew>(target);
    }
}

void* __cdecl hkRfsRead(char* source) {
    if (!source || !*source || IsEffectResourcePath(source)) return oRfsRead(source);
    ResolveRfNewFrom91EBC0();
    if (!g_fnRfNew) return oRfsRead(source);

    char lower[260]{};
    size_t len = 0;
    RfsCache::Fnv1aLowerAscii(source, lower, sizeof(lower), len);
    const std::string key(lower, len);

    std::vector<uint8_t> cached;
    if (g_rfsPayloadCache.Get(key, cached) && !cached.empty()) {
        void* buf = g_fnRfNew(cached.size());
        if (buf) {
            std::memcpy(buf, cached.data(), cached.size());
            return buf;
        }
    }

    using t_StrInit = void*(__thiscall*)(void*, const char*, size_t);
    using t_MapFind = void*(__thiscall*)(void*, int**, void*);
    using t_RfFree = void(__cdecl*)(void*);
    struct RfStdString {
        uint32_t allocator = 0;
        union {
            char buf[16];
            char* ptr;
        } u{};
        size_t len = 0;
        size_t cap = 15;
    } rfStr{};
    auto fnStrInit = reinterpret_cast<t_StrInit>(g_base + kRvaRfsStrInit);
    auto fnMapFind = reinterpret_cast<t_MapFind>(g_base + kRvaRfsMapFind);
    auto fnRfFree = reinterpret_cast<t_RfFree>(g_base + kRvaRfFree);
    const size_t bucketIdx = 3u * (len % 10u);
    void* mapTree = reinterpret_cast<void*>(g_base + kRvaRfsMapBuckets + bucketIdx * 4u);
    void* endNode = *reinterpret_cast<void* const*>(g_base + kRvaRfsMapEndNodes + bucketIdx * 4u);

    fnStrInit(&rfStr, source, len);
    int* node = nullptr;
    fnMapFind(mapTree, &node, &rfStr);
    if (rfStr.cap >= 16u && rfStr.u.ptr) {
        fnRfFree(rfStr.u.ptr);
    }
    if (!node || node == static_cast<int*>(endNode)) {
        return oRfsRead(source);
    }

    const uint32_t pathCap = static_cast<uint32_t>(node[16]);
    const char* rfsPath = (pathCap < 16u)
                              ? reinterpret_cast<const char*>(node + 11)
                              : reinterpret_cast<const char*>(static_cast<uintptr_t>(node[11]));
    const uint32_t fileOffset = static_cast<uint32_t>(node[17]);
    const uint32_t fileSize = static_cast<uint32_t>(node[18]);
    if (!rfsPath || fileSize == 0u || fileSize > (64u * 1024u * 1024u)) {
        return oRfsRead(source);
    }

    void* outBuf = g_fnRfNew(fileSize);
    if (!outBuf) return nullptr;
    if (g_rfsHandlePool.ReadAt(rfsPath, fileOffset, outBuf, fileSize)) {
        g_rfsPayloadCache.Put(key, static_cast<const uint8_t*>(outBuf), fileSize);
        return outBuf;
    }
    fnRfFree(outBuf);
    return oRfsRead(source);
}

void* __fastcall hkDdsXor1(char* data128, void*) {
    if (data128 && g_base) {
        RfsCache::Sse2Xor128Bytes(data128, reinterpret_cast<const uint32_t*>(g_base + kRvaDdsXorKey1));
        return data128 + 132;
    }
    return oDdsXor1(data128);
}

void* __fastcall hkDdsXor2(char* data128, void*) {
    if (data128 && g_base) {
        RfsCache::Sse2Xor128Bytes(data128, reinterpret_cast<const uint32_t*>(g_base + kRvaDdsXorKey2));
        return data128 + 132;
    }
    return oDdsXor2(data128);
}

} // namespace

void Init() {
    if (g_initialized) return;
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_base) return;

    QueryPerformanceFrequency(&g_qpcFreq);
    QueryPerformanceCounter(&g_lastPresentQpc);
    g_qpcReady = (g_qpcFreq.QuadPart > 0);
    g_governor.Reset();
    SynaptixThreadPool::Get().Init();
    g_lastNetPumpMs = GetTimeMs();

    InstallHook(g_base, kRvaUpdateActorVisual, reinterpret_cast<void*>(&hkUpdateActorVisual), &oUpdateActorVisual);
    InstallHook(g_base, kRvaRenderActor, reinterpret_cast<void*>(&hkRenderActor), &oRenderActor);
    InstallHook(g_base, kRvaDrawPlayerNameplateEntry, reinterpret_cast<void*>(&hkDrawPlayerNameplateEntry), &oDrawPlayerNameplateEntry);
    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaDrawParticleEmitter, reinterpret_cast<void*>(&hkDrawParticleEmitter), &oDrawParticleEmitter);
    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaAzirangRefraction, reinterpret_cast<void*>(&hkAzirangRefraction), &oAzirangRefraction);
    InstallHook(g_base, kRvaRenderShadows, reinterpret_cast<void*>(&hkRenderShadows), &oRenderShadows);
    InstallHook(g_base, kRvaGetDynLightCount, reinterpret_cast<void*>(&hkGetDynLightCount), &oGetDynLightCount);
    InstallHook(g_base, kRvaDrawPlayerNameplate, reinterpret_cast<void*>(&hkDrawPlayerNameplate), &oDrawPlayerNameplate);
    InstallHook(g_base, kRvaFontDraw, reinterpret_cast<void*>(&hkFontDraw), &oFontDraw);
    InstallHook(g_base, kRvaSpineTransform, reinterpret_cast<void*>(&hkSpineTransform), &oSpineTransform);
    InstallHook(g_base, kRvaUploadSubmeshBones, reinterpret_cast<void*>(&hkUploadSubmeshBones), &oUploadSubmeshBones);
    InstallHook(g_base, kRvaEvalModelBones, reinterpret_cast<void*>(&hkEvalModelBones), &oEvalModelBones);
#if defined(_M_IX86)
    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaRenderSkillEffectSlot, reinterpret_cast<void*>(&hkRenderSkillEffectSlot), &oRenderSkillEffectSlot);
#endif
    InstallHook(g_base, kRvaActorHitLight, reinterpret_cast<void*>(&hkActorHitLight), &oActorHitLight);

    InstallHook(g_base, kRvaMatMulD3DX, reinterpret_cast<void*>(&hkMatMulD3DX), &oMatMulD3DX);
    InstallHook(g_base, kRvaMatMulR3, reinterpret_cast<void*>(&hkMatMulR3), &oMatMulR3);
    InstallHook(g_base, kRvaTransformProjR3, reinterpret_cast<void*>(&hkTransformProjR3), &oTransformProjR3);
    InstallHook(g_base, kRvaTransformAffineR3, reinterpret_cast<void*>(&hkTransformAffineR3), &oTransformAffineR3);
    InstallHook(g_base, kRvaProfBegin, reinterpret_cast<void*>(&hkProfBegin), &oProfBegin);
    InstallHook(g_base, kRvaProfEnd, reinterpret_cast<void*>(&hkProfEnd), &oProfEnd);
    InstallHook(g_base, kRvaProfMark, reinterpret_cast<void*>(&hkProfMark), &oProfMark);
    InstallHook(g_base, kRvaNetUpdate, reinterpret_cast<void*>(&hkNetUpdate), &oNetUpdate);
    InstallHook(g_base, kRvaActorMove, reinterpret_cast<void*>(&hkActorMove), &oActorMove);
    InstallHook(g_base, kRvaActorVis, reinterpret_cast<void*>(&hkActorVis), &oActorVis);
    InstallHook(g_base, kRvaActorAnim, reinterpret_cast<void*>(&hkActorAnim), &oActorAnim);
    InstallHook(g_base, kRvaEffectUpdate, reinterpret_cast<void*>(&hkEffectUpdate), &oEffectUpdate);
    InstallHook(g_base, kRvaActorDraw, reinterpret_cast<void*>(&hkActorDraw), &oActorDraw);
    InstallHook(g_base, kRvaDeferredOpaque, reinterpret_cast<void*>(&hkDeferredOpaque), &oDeferredOpaque);
    InstallHook(g_base, kRvaDeferredAlpha, reinterpret_cast<void*>(&hkDeferredAlpha), &oDeferredAlpha);
    InstallHook(g_base, kRvaPlates1, reinterpret_cast<void*>(&hkPlates1), &oPlates1);
    InstallHook(g_base, kRvaPlates2, reinterpret_cast<void*>(&hkPlates2), &oPlates2);

    InstallHook(g_base, kRvaResetModelMat, reinterpret_cast<void*>(&hkResetModelMat), &oResetModelMat);
    InstallHook(g_base, kRvaApplySubmeshMat, reinterpret_cast<void*>(&hkApplySubmeshMat), &oApplySubmeshMat);
    InstallHook(g_base, kRvaHasEquipGlow, reinterpret_cast<void*>(&hkHasEquipGlow), &oHasEquipGlow);
    InstallHook(g_base, kRvaApplyMatByName, reinterpret_cast<void*>(&hkApplyMatByName), &oApplyMatByName);
    InstallHook(g_base, kRvaApplyEquipMat911D80, reinterpret_cast<void*>(&hkApplyEquipMat911D80), &oApplyEquipMat911D80);
    InstallHook(g_base, kRvaApplyEquipMat9122A0, reinterpret_cast<void*>(&hkApplyEquipMat9122A0), &oApplyEquipMat9122A0);
    InstallHook(g_base, kRvaLinkModelBones, reinterpret_cast<void*>(&hkLinkModelBones), &oLinkModelBones);
    InstallHook(g_base, kRvaSetBoneOverrideMat, reinterpret_cast<void*>(&hkSetBoneOverrideMat), &oSetBoneOverrideMat);
    InstallHook(g_base, kRvaPlayerBoneCopy, reinterpret_cast<void*>(&hkPlayerBoneCopy), &oPlayerBoneCopy);
    InstallHook(g_base, kRvaPlayerProcAnim, reinterpret_cast<void*>(&hkPlayerProcAnim), &oPlayerProcAnim);
    InstallHook(g_base, kRvaPlayerPreAnim, reinterpret_cast<void*>(&hkPlayerPreAnim), &oPlayerPreAnim);
    InstallHook(g_base, kRvaD3DXMatMulThunk, reinterpret_cast<void*>(&hkD3DXMatMulThunk), &oD3DXMatMulThunk);
    InstallHook(g_base, kRvaD3DXVec3TransThunk, reinterpret_cast<void*>(&hkD3DXVec3TransThunk), &oD3DXVec3TransThunk);
    InstallHook(g_base, kRvaMeshDraw918280, reinterpret_cast<void*>(&hkMeshDraw918280), &oMeshDraw918280);
    InstallHook(g_base, kRvaGlowQueuePush, reinterpret_cast<void*>(&hkGlowQueuePush), &oGlowQueuePush);
    InstallHook(g_base, kRvaGlowQueueClear, reinterpret_cast<void*>(&hkGlowQueueClear), &oGlowQueueClear);
    InstallHook(g_base, kRvaEffSlotUpdate, reinterpret_cast<void*>(&hkEffSlotUpdate), &oEffSlotUpdate);
    InstallHook(g_base, kRvaEffProjUpdate, reinterpret_cast<void*>(&hkEffProjUpdate), &oEffProjUpdate);
    InstallHook(g_base, kRvaTargetUiRender, reinterpret_cast<void*>(&hkTargetUiRender), &oTargetUiRender);

    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaFindActor512FC0, reinterpret_cast<void*>(&hkFindActor512FC0), &oFindActor512FC0);
    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaCleanMagicEff7704E0, reinterpret_cast<void*>(&hkCleanMagicEff7704E0), &oCleanMagicEff7704E0);
    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaShouldSkipVisualEffect77A200, reinterpret_cast<void*>(&hkShouldSkipVisualEffect77A200), &oShouldSkipVisualEffect77A200);
    InstallHook(g_base, kRvaActorVisCheck75F490, reinterpret_cast<void*>(&hkActorVisCheck75F490), &oActorVisCheck75F490);
    InstallHook(g_base, kRvaActorLosCheck442BF0, reinterpret_cast<void*>(&hkActorLosCheck442BF0), &oActorLosCheck442BF0);
    InstallHook(g_base, kRvaRayLos5C3370, reinterpret_cast<void*>(&hkRayLos5C3370), &oRayLos5C3370);
    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaDispatchEffectEvent782070, reinterpret_cast<void*>(&hkDispatchEffectEvent782070), &oDispatchEffectEvent782070);
    InstallHook(g_base, kRvaActorVisStep513B50, reinterpret_cast<void*>(&hkActorVisStep513B50), &oActorVisStep513B50);
    InstallHook(g_base, kRvaPlates1Actor515410, reinterpret_cast<void*>(&hkPlates1Actor515410), &oPlates1Actor515410);
    InstallHook(g_base, kRvaPlates2Actor5157D0, reinterpret_cast<void*>(&hkPlates2Actor5157D0), &oPlates2Actor5157D0);
    InstallHook(g_base, kRvaAnimNeedFull440130, reinterpret_cast<void*>(&hkAnimNeedFull440130), &oAnimNeedFull440130);
    // Unhooked for 100% native skill/force visual effect fidelity:
    // InstallHook(g_base, kRvaShouldSkipTargetEffect77A260, reinterpret_cast<void*>(&hkShouldSkipTargetEffect77A260), &oShouldSkipTargetEffect77A260);
    // Stage F: unhooked pass-through (~1,800 trampoline calls/frame eliminated).
    // InstallHook(g_base, kRvaShouldRenderPart454450, reinterpret_cast<void*>(&hkShouldRenderPart454450), &oShouldRenderPart454450);

    InstallHook(g_base, kRvaNetPumpWinMain, reinterpret_cast<void*>(&hkNetPumpWinMain), &oNetPumpWinMain);
    InstallHook(g_base, kRvaPlaySound, reinterpret_cast<void*>(&hkPlaySound), &oPlaySound);
    InstallHook(g_base, kRvaMapTeardown, reinterpret_cast<void*>(&hkMapTeardown), &oMapTeardown);
    InstallHook(g_base, kRvaFreeAniRecord, reinterpret_cast<void*>(&hkFreeAniRecord), &oFreeAniRecord);
    InstallHook(g_base, kRvaResLookupLower, reinterpret_cast<void*>(&hkResLookupLower), &oResLookupLower);
    InstallHook(g_base, kRvaResRegister, reinterpret_cast<void*>(&hkResRegister), &oResRegister);
    InstallHook(g_base, kRvaBoneNameLookup, reinterpret_cast<void*>(&hkBoneNameLookup), &oBoneNameLookup);
    InstallHook(g_base, kRvaRpkOpen, reinterpret_cast<void*>(&hkRpkOpen), &oRpkOpen);
    InstallHook(g_base, kRvaRpkExists, reinterpret_cast<void*>(&hkRpkExists), &oRpkExists);
    InstallHook(g_base, kRvaRpkSize, reinterpret_cast<void*>(&hkRpkSize), &oRpkSize);
    InstallHook(g_base, kRvaRfsRead, reinterpret_cast<void*>(&hkRfsRead), &oRfsRead);
    InstallHook(g_base, kRvaDdsXor1, reinterpret_cast<void*>(&hkDdsXor1), &oDdsXor1);
    InstallHook(g_base, kRvaDdsXor2, reinterpret_cast<void*>(&hkDdsXor2), &oDdsXor2);
    oRpkOpenSingle = reinterpret_cast<t_RpkOpenSingle>(g_base + kRvaRpkOpenSingle);

    g_initialized = true;
}

void Shutdown() {
    if (!g_initialized) return;
    SynaptixThreadPool::Get().DrainBarrier();
    FlushDeferredAniFrees();
    SynaptixThreadPool::Get().Shutdown();

    if (g_base) {
        for (uintptr_t rva : {kRvaUpdateActorVisual, kRvaRenderActor, kRvaDrawPlayerNameplateEntry,
                              kRvaDrawParticleEmitter, kRvaAzirangRefraction, kRvaRenderShadows,
                              kRvaGetDynLightCount, kRvaDrawPlayerNameplate, kRvaFontDraw,
                              kRvaSpineTransform, kRvaUploadSubmeshBones, kRvaEvalModelBones,
                              kRvaActorHitLight, kRvaMatMulD3DX, kRvaMatMulR3,
                              kRvaTransformProjR3, kRvaTransformAffineR3, kRvaProfBegin,
                              kRvaProfEnd, kRvaProfMark, kRvaNetUpdate, kRvaActorMove,
                              kRvaActorVis, kRvaActorAnim, kRvaEffectUpdate, kRvaActorDraw,
                              kRvaDeferredOpaque, kRvaDeferredAlpha, kRvaPlates1, kRvaPlates2,
                              kRvaResetModelMat, kRvaApplySubmeshMat, kRvaHasEquipGlow,
                              kRvaApplyMatByName, kRvaApplyEquipMat911D80, kRvaApplyEquipMat9122A0,
                              kRvaLinkModelBones, kRvaSetBoneOverrideMat, kRvaPlayerBoneCopy,
                              kRvaPlayerProcAnim, kRvaPlayerPreAnim, kRvaD3DXMatMulThunk,
                              kRvaD3DXVec3TransThunk, kRvaMeshDraw918280, kRvaGlowQueuePush,
                              kRvaGlowQueueClear, kRvaEffSlotUpdate, kRvaEffProjUpdate,
                              kRvaTargetUiRender, kRvaFindActor512FC0, kRvaCleanMagicEff7704E0,
                              kRvaShouldSkipVisualEffect77A200, kRvaActorVisCheck75F490,
                              kRvaActorLosCheck442BF0, kRvaRayLos5C3370,
                              kRvaDispatchEffectEvent782070, kRvaActorVisStep513B50,
                              kRvaPlates1Actor515410, kRvaPlates2Actor5157D0,
                              kRvaAnimNeedFull440130, kRvaShouldSkipTargetEffect77A260,
                              kRvaShouldRenderPart454450, kRvaNetPumpWinMain, kRvaPlaySound,
                              kRvaMapTeardown, kRvaFreeAniRecord, kRvaResLookupLower,
                              kRvaResRegister, kRvaBoneNameLookup, kRvaRpkOpen,
                              kRvaRpkExists, kRvaRpkSize, kRvaRfsRead,
                              kRvaDdsXor1, kRvaDdsXor2}) {
            MH_DisableHook(reinterpret_cast<void*>(g_base + rva));
        }
#if defined(_M_IX86)
        MH_DisableHook(reinterpret_cast<void*>(g_base + kRvaRenderSkillEffectSlot));
#endif
    }
    ClearRun13Caches();
    g_p5CrowdBuckets.clear();
    g_plates2ThisFrame = 0u;
    g_plates1PrevalidatedActor = nullptr;
    g_sceneScaleCrowdActive = false;
    g_cachedBoneMgrSelf = nullptr;
    g_cachedD3DDev = 0;
    g_cachedSetVsConstF = nullptr;
    g_cachedCrowdHandle = nullptr;
    g_p5v2CaptureActive = false;
    g_fnRfNew = nullptr;
    g_initialized = false;
}

void OnPresent() {
    float curFrameMs = 0.0f;
    if (g_qpcReady) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        curFrameMs = static_cast<float>(
            (static_cast<double>(now.QuadPart - g_lastPresentQpc.QuadPart) * 1000.0) /
            static_cast<double>(g_qpcFreq.QuadPart));
        g_lastPresentQpc = now;
        g_governor.OnFrameEnd(curFrameMs);
    }

    // Zero-overhead F9 60-Frame 500-Bot CPU Profiler -> Synaptix_WarProfile.log
    {
        static bool s_f9WasDown = false;
        static bool s_f9Active = false;
        static uint32_t s_f9Frames = 0;
        static uint32_t s_f9CaptureIdx = 0;
        static uint64_t s_f9StartTsc = 0;
        static double s_f9TotalWallMs = 0.0;
        static RfPhaseCounters s_f9StartCounters{};
        static uint64_t s_f9StartVisHits = 0;
        static uint64_t s_f9StartMatA5Hits = 0;
        static uint64_t s_f9StartShadowsCycles = 0;
        static uint64_t s_f9StartRenderActCycles = 0;
        static uint64_t s_f9StartUpdVisCycles = 0;
        static uint64_t s_f9StartLinkBonesCycles = 0;
        static uint64_t s_f9StartBoneOvrCycles = 0;
        static uint64_t s_f9StartSpineCycles = 0;
        static uint64_t s_f9StartAdvClkCycles = 0;
        static Synaptix::Renderer::RendererPerfCounters s_f9StartGpu{};
        const bool f9Down = (!s_f9Active && (g_frameCounter & 3u) == 0u) ? ((GetAsyncKeyState(VK_F9) & 0x8000) != 0) : false;
        if (f9Down && !s_f9WasDown && !s_f9Active) {
            s_f9Active = true;
            s_f9Frames = 0;
            s_f9TotalWallMs = 0.0;
            s_f9StartTsc = __rdtsc();
            s_f9StartCounters = g_phaseCounters;
            s_f9StartVisHits = g_diagVisCacheHits;
            s_f9StartMatA5Hits = g_diagMatA5Hits;
            s_f9StartShadowsCycles = g_diagShadowsCycles;
            s_f9StartRenderActCycles = g_diagRenderActCycles;
            s_f9StartUpdVisCycles = g_diagUpdVisCycles;
            s_f9StartLinkBonesCycles = g_diagLinkBonesCycles;
            s_f9StartBoneOvrCycles = g_diagBoneOvrCycles;
            s_f9StartSpineCycles = g_diagSpineCycles;
            s_f9StartAdvClkCycles = g_diagAdvClkCycles;
            g_diagActor1117Seen = 0u;
            g_diagActor146Mask = 0u;
            s_f9StartGpu = {};
            if (Hooks::D3D::g_pd3dDevice) {
                Synaptix::Client::Renderer::QueryBridgePerfCounters(Hooks::D3D::g_pd3dDevice, s_f9StartGpu);
            }
            g_f9ProfilerLock = true;
            g_profileCaptureActive = true;
        }
        s_f9WasDown = f9Down;
        if (s_f9Active) {
            ++s_f9Frames;
            if (curFrameMs > 0.0f && curFrameMs < 500.0f) s_f9TotalWallMs += curFrameMs;
            if (s_f9Frames >= 60u) {
                const uint64_t totalTsc = __rdtsc() - s_f9StartTsc;
                const double cyclesPerMs = (s_f9TotalWallMs > 1.0 && totalTsc > 0)
                                               ? (static_cast<double>(totalTsc) / s_f9TotalWallMs)
                                               : 3000000.0;
                const double invFrames = 1.0 / static_cast<double>(s_f9Frames);
                auto toMs = [&](uint64_t cur, uint64_t prev) -> double {
                    return (cur >= prev) ? (static_cast<double>(cur - prev) / cyclesPerMs) * invFrames : 0.0;
                };
                auto toCnt = [&](uint64_t cur, uint64_t prev) -> double {
                    return (cur >= prev) ? static_cast<double>(cur - prev) * invFrames : 0.0;
                };
                const RfPhaseCounters& c = g_phaseCounters;
                const RfPhaseCounters& p = s_f9StartCounters;
                Synaptix::Renderer::RendererPerfCounters endGpu{};
                if (Hooks::D3D::g_pd3dDevice) {
                    Synaptix::Client::Renderer::QueryBridgePerfCounters(Hooks::D3D::g_pd3dDevice, endGpu);
                }
                FILE* fp = nullptr;
                fopen_s(&fp, "Synaptix_WarProfile.log", "a");
                if (fp) {
                    const double avgWallMs = s_f9TotalWallMs * invFrames;
                    const double avgFps = (avgWallMs > 0.01) ? (1000.0 / avgWallMs) : 0.0;
                    std::fprintf(fp,
                        "=== SYNAPTIX F9 WAR PROFILE #%u (frames=%u, avgWall=%.2fms / %.1f FPS, actorsSeen=%.1f, rendered=%.1f) ===\n"
                        "  rfFrameTotal=%.2fms | net=%.2fms | move=%.2fms | vis=%.2fms | anim=%.2fms | effUpd=%.2fms\n"
                        "  mapDraw=%.2fms | actDraw=%.2fms | defOp=%.2fms | defAl=%.2fms | eff1=%.2fms | eff2=%.2fms | ui=%.2fms\n"
                        "  [SubPhases] bones=%.2fms(run=%.0f,skip=%.0f) | boneUp=%.2fms(calls=%.0f) | boneCopy=%.2fms\n"
                        "              meshDraw=%.2fms | mat=%.2fms(hit=%.0f,miss=%.0f) | procAnim=%.2fms | preAnim=%.2fms\n"
                        "              plates=%.2fms(p1=%.2f,p2=%.2f,drawn=%.0f) | partDraw=%.2fms(calls=%.0f) | glowQ=%.2fms(calls=%.0f)\n"
                        "              effSlot=%.2fms | effProj=%.2fms | skillEffCalls=%.0f | findActor=%.0f(hit=%.0f)\n"
                        "  [Diag] localValid=%u | a1117=%u | a146Mask=0x%X | matA5=%.0f | visSkip=%.0f | visCacheHit=%.0f | losSkip=%.0f | animSkip=%.0f | pAnimSkip=%.0f\n"
                        "  [GPU]  draws=%.0f | progVs=%.0f | vsCbMaps=%.0f | vsRingWraps=%.0f | ffPsCbMaps=%.0f | instDraws=%.0f | instTotal=%.0f\n"
                        "  [Crowd] flushes=%.1f | flushMs=%.2f (mapMs=%.2f, drawMs=%.2f) | stageKB=%.0f (baseKB=%.0f, boneKB=%.0f) | baseUp=%.0f | boneUp=%.0f | baseRegs=%u | cb2Maps=%.0f\n"
                        "  [Act]  renderAct=%.2fms | shadows=%.2fms | presentMs=%.2fms\n"
                        "  [UI]   drawDP=%.0f | drawDPUP=%.0f | upFlush=%.0f | upMerged=%.0f | sbApply=%.0f\n"
                        "  [AnimSub] updVis=%.2fms | linkBones=%.2fms | boneOvr=%.2fms | spine=%.2fms | advClk=%.2fms\n\n",
                        ++s_f9CaptureIdx, s_f9Frames, avgWallMs, avgFps,
                        toCnt(c.actorsSeen, p.actorsSeen), toCnt(c.actorsRendered, p.actorsRendered),
                        toMs(c.rfFrameTotalCycles, p.rfFrameTotalCycles),
                        toMs(c.netCycles, p.netCycles), toMs(c.moveCycles, p.moveCycles),
                        toMs(c.visCycles, p.visCycles), toMs(c.animCycles, p.animCycles),
                        toMs(c.effUpdCycles, p.effUpdCycles),
                        toMs(c.mapDrawCycles, p.mapDrawCycles), toMs(c.actDrawCycles, p.actDrawCycles),
                        toMs(c.defOpCycles, p.defOpCycles), toMs(c.defAlCycles, p.defAlCycles),
                        toMs(c.effDraw1Cycles, p.effDraw1Cycles), toMs(c.effDraw2Cycles, p.effDraw2Cycles),
                        toMs(c.uiAllCycles, p.uiAllCycles),
                        toMs(c.bonesCycles, p.bonesCycles), toCnt(c.boneEvalRun, p.boneEvalRun), toCnt(c.boneEvalSkip, p.boneEvalSkip),
                        toMs(c.boneUpCycles, p.boneUpCycles), toCnt(c.boneUpCalls, p.boneUpCalls),
                        toMs(c.boneCopyCycles, p.boneCopyCycles),
                        toMs(c.meshDrawCycles, p.meshDrawCycles),
                        toMs(c.matCycles, p.matCycles), toCnt(c.matCacheHit, p.matCacheHit), toCnt(c.matCacheMiss, p.matCacheMiss),
                        toMs(c.playerProcAnimCycles, p.playerProcAnimCycles), toMs(c.playerPreAnimCycles, p.playerPreAnimCycles),
                        toMs(c.platesCycles, p.platesCycles), toMs(c.plates1Cycles, p.plates1Cycles),
                        toMs(c.plates2Cycles, p.plates2Cycles), toCnt(c.platesDrawn, p.platesDrawn),
                        toMs(c.partDrawCycles, p.partDrawCycles), toCnt(c.partDrawCalls, p.partDrawCalls),
                        toMs(c.glowQueueCycles, p.glowQueueCycles), toCnt(c.glowQueueCalls, p.glowQueueCalls),
                        toMs(c.effSlotUpdCycles, p.effSlotUpdCycles), toMs(c.effProjUpdCycles, p.effProjUpdCycles),
                        toCnt(c.skillEffCalls, p.skillEffCalls),
                        toCnt(c.findActorCalls, p.findActorCalls), toCnt(c.findActorHits, p.findActorHits),
                        g_localPosValid ? 1u : 0u, g_diagActor1117Seen, g_diagActor146Mask,
                        toCnt(g_diagMatA5Hits, s_f9StartMatA5Hits),
                        toCnt(c.visSkip, p.visSkip), toCnt(g_diagVisCacheHits, s_f9StartVisHits),
                        toCnt(c.losSkip, p.losSkip), toCnt(c.animFullSkip, p.animFullSkip),
                        toCnt(c.playerAnimSkip, p.playerAnimSkip),
                        toCnt(endGpu.drawCalls, s_f9StartGpu.drawCalls),
                        toCnt(endGpu.drawProgVs, s_f9StartGpu.drawProgVs),
                        toCnt(endGpu.progVsCbMaps, s_f9StartGpu.progVsCbMaps),
                        toCnt(endGpu.progVsRingMidFrameWraps, s_f9StartGpu.progVsRingMidFrameWraps),
                        toCnt(endGpu.ffPsCbMaps, s_f9StartGpu.ffPsCbMaps),
                        toCnt(endGpu.instancedCrowdDraws, s_f9StartGpu.instancedCrowdDraws),
                        toCnt(endGpu.instancedCrowdInstances, s_f9StartGpu.instancedCrowdInstances),
                        toCnt(endGpu.crowdFlushes, s_f9StartGpu.crowdFlushes),
                        toMs(endGpu.crowdFlushCycles, s_f9StartGpu.crowdFlushCycles),
                        toMs(endGpu.crowdMapCycles, s_f9StartGpu.crowdMapCycles),
                        toMs(endGpu.crowdDrawCycles, s_f9StartGpu.crowdDrawCycles),
                        toCnt(endGpu.crowdStageBytes, s_f9StartGpu.crowdStageBytes) / 1024.0,
                        toCnt(endGpu.crowdBaseBytes, s_f9StartGpu.crowdBaseBytes) / 1024.0,
                        toCnt(endGpu.crowdBoneBytes, s_f9StartGpu.crowdBoneBytes) / 1024.0,
                        toCnt(endGpu.crowdBaseUploads, s_f9StartGpu.crowdBaseUploads),
                        toCnt(endGpu.crowdBoneUploads, s_f9StartGpu.crowdBoneUploads),
                        endGpu.crowdLastBaseVecCount,
                        toCnt(endGpu.crowdInstBaseCbMaps, s_f9StartGpu.crowdInstBaseCbMaps),
                        toMs(g_diagRenderActCycles, s_f9StartRenderActCycles),
                        toMs(g_diagShadowsCycles, s_f9StartShadowsCycles),
                        toMs(endGpu.presentSwapCycles, s_f9StartGpu.presentSwapCycles),
                        toCnt(endGpu.drawDP, s_f9StartGpu.drawDP),
                        toCnt(endGpu.drawDPUP, s_f9StartGpu.drawDPUP),
                        toCnt(endGpu.dpupBatchFlushes, s_f9StartGpu.dpupBatchFlushes),
                        toCnt(endGpu.dpupBatchedDraws, s_f9StartGpu.dpupBatchedDraws),
                        toCnt(endGpu.stateBlockApplies, s_f9StartGpu.stateBlockApplies),
                        toMs(g_diagUpdVisCycles, s_f9StartUpdVisCycles),
                        toMs(g_diagLinkBonesCycles, s_f9StartLinkBonesCycles),
                        toMs(g_diagBoneOvrCycles, s_f9StartBoneOvrCycles),
                        toMs(g_diagSpineCycles, s_f9StartSpineCycles),
                        toMs(g_diagAdvClkCycles, s_f9StartAdvClkCycles));
                    std::fclose(fp);
                }
                s_f9Active = false;
                g_f9ProfilerLock = false;
                g_profileCaptureActive = false;
            }
        }
    }

    ++g_frameCounter;
    ResetAosBoneArenaFrame();
    SynaptixThreadPool::Get().Arena().Flip(g_frameCounter);
    std::memcpy(g_prevRenderedSet, g_currRenderedSet, sizeof(g_currRenderedSet));
    std::memset(g_currRenderedSet, 0, sizeof(g_currRenderedSet));
    if (++g_validatedFrameGen == 0u) {
        std::memset(g_validatedModelSet, 0, sizeof(g_validatedModelSet));
        std::memset(g_validatedActorSet, 0, sizeof(g_validatedActorSet));
        g_validatedFrameGen = 1u;
    }
    std::swap(g_currInFrustumSet, g_prevInFrustumSet);
    g_inFrustumPrevGen = g_inFrustumCurrGen;
    if (++g_inFrustumCurrGen == 0u) {
        std::memset(g_inFrustumSetA, 0, sizeof(g_inFrustumSetA));
        std::memset(g_inFrustumSetB, 0, sizeof(g_inFrustumSetB));
        g_inFrustumPrevGen = 1u;
        g_inFrustumCurrGen = 2u;
    }
    ++g_charMgrGen;
    g_frameTimeMs = GetTimeMs();
    g_lastFrameActors = g_actorsThisFrame;
    if (g_lastFrameActors > 40u) {
        g_sceneScaleCrowdActive = true;
    } else if (g_lastFrameActors < 25u) {
        g_sceneScaleCrowdActive = false;
    }
    g_actorsThisFrame = 0;
    g_renderedActorsThisFrame = 0;
    g_azirangEmitterCount = 0;
    g_azirangTotalThisFrame = 0;
    g_nameplatesThisFrame = 0;
    g_particlesThisFrame = 0;
    g_skillEffectsThisFrame = 0;
    g_actorLightsThisFrame = 0;
    g_currentActorBoneLodMode = 0;
    g_inNameplate = false;
    g_plateDrewThisCall = false;
    g_inVisCheckSkipLos = false;
    g_inRenderActor = false;
    g_inActorDraw = false;
    g_renderActorPriority = false;
    g_renderActorDistSq = 0.0f;
    g_glowQueuesThisFrame = 0u;
    g_plates2ThisFrame = 0u;
    g_plates1PrevalidatedActor = nullptr;
    g_frameGlobalsReady = false;
    g_localPlayer = nullptr;
    g_localPosValid = false;
    g_targetMgr = nullptr;
    g_targetMgrValid = false;
    g_cameraPosValid = false;
    g_frustumValid = false;
    g_cachedBoneMgrSelf = nullptr;
    g_cachedD3DDev = 0;
    g_cachedSetVsConstF = nullptr;
    g_cachedCrowdHandle = nullptr;
    g_p5v2CaptureActive = false;
    g_last9122A0Model = 0;
    g_matCaptureActive = false;
    g_capture9122A0Active = false;
    g_capture911D80Active = false;
    g_in9122A0FastCall = false;
    g_matTimerDepth = 0;
}

void SetProfileCaptureActive(bool active) {
    g_profileCaptureActive = active || g_f9ProfilerLock;
}

void QueryPhaseCounters(RfPhaseCounters& out) {
    out = g_phaseCounters;
    out.safeReadQueries = SafeRead::TotalQueries().load(std::memory_order_relaxed);
    out.safeReadEvictions = SafeRead::TotalEvictions().load(std::memory_order_relaxed);
}

float GetRecommendedSceneRenderScale() {
    return g_governor.RecommendedSceneRenderScale(g_sceneScaleCrowdActive);
}

} // namespace WarRenderOptimizer
} // namespace NativeFix
