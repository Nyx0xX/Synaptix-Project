#include "nativefix/WarRenderOptimizer.h"
#include "hooks/D3D.h"
#include "core/SafeRead.h"
#include "MinHook.h"

#include <windows.h>
#include <emmintrin.h>
#include <intrin.h>
#include <algorithm>
#include <cstdint>
#include <cstring>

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

using t_TimeGetTime = DWORD(WINAPI*)();
t_TimeGetTime g_fnTimeGetTime = nullptr;
bool g_timeGetTimeResolved = false;
DWORD g_frameTimeMs = 0;
uint32_t g_charMgrGen = 1u;
bool g_plateDrewThisCall = false;
bool g_inVisCheckSkipLos = false;
bool g_inRenderActor = false;
bool g_renderActorPriority = false;
float g_renderActorDistSq = 0.0f;
uint32_t g_glowQueuesThisFrame = 0u;
uint32_t g_plates2ThisFrame = 0u;
bool g_sceneScaleCrowdActive = false;
const void* g_currRenderedSet[256]{};
const void* g_prevRenderedSet[256]{};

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
    const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 5u) * 2654435761u) & 255u;
    for (uint32_t p = 0; p < 256u; ++p) {
        const uint32_t slot = (h + p) & 255u;
        if (!g_currRenderedSet[slot] || g_currRenderedSet[slot] == actor) {
            g_currRenderedSet[slot] = actor;
            return;
        }
    }
}

bool WasRenderedLastFrame(const void* actor) {
    if (!actor) return false;
    const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 5u) * 2654435761u) & 255u;
    for (uint32_t p = 0; p < 256u; ++p) {
        const uint32_t slot = (h + p) & 255u;
        const void* entry = g_prevRenderedSet[slot];
        if (!entry) return false;
        if (entry == actor) return true;
    }
    return false;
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

struct BoneEvalCacheEntry {
    int model = 0;
    uint32_t keyframe672 = 0;
    uint32_t flag704 = 0;
    uint32_t flag708 = 0;
    uint32_t frame = 0;
};

constexpr uint32_t kBoneEvalCacheSize = 256u;
BoneEvalCacheEntry g_boneEvalCache[kBoneEvalCacheSize]{};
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

    const uintptr_t ppMgr = g_base + kRvaTargetMgrPtr;
    if (SafeRead::Readable(ppMgr, sizeof(uintptr_t))) {
        g_targetMgr = *reinterpret_cast<void* const*>(ppMgr);
        g_targetMgrValid = (g_targetMgr != nullptr) &&
                           SafeRead::Readable(reinterpret_cast<uintptr_t>(g_targetMgr), sizeof(int32_t) * 2u);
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
    if (!vtable || !SafeRead::Readable(vtable + 64u, sizeof(uintptr_t))) return nullptr;
    return *reinterpret_cast<const t_HasFlag*>(vtable + 64u);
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
            g_markUiStartTsc = now;
        }
    }
    if (isUiFlip) {
        Hooks::D3D::OnBeforeUIFlipRender();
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
    return oActorVis(self);
}

int __fastcall hkActorAnim(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.animCycles);
    return oActorAnim(self);
}

void __cdecl hkEffectUpdate() {
    ScopedPhaseTimer timer(g_phaseCounters.effUpdCycles);
    oEffectUpdate();
}

int __fastcall hkActorDraw(void* self, void*) {
    ScopedPhaseTimer timer(g_phaseCounters.actDrawCycles);
    return oActorDraw(self);
}

int __fastcall hkDeferredOpaque(void* self, void*, void* a2) {
    ScopedPhaseTimer timer(g_phaseCounters.defOpCycles);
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
    }

    const uintptr_t modelAddr = static_cast<uintptr_t>(a2);
    if (!SafeRead::Readable(modelAddr + 536u, sizeof(uint32_t))) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }
    const uint32_t v6 = *reinterpret_cast<const uint32_t*>(modelAddr + 536u);
    if (!v6) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }
    const uintptr_t v8 = static_cast<uintptr_t>(v6) + 5803u * static_cast<uint32_t>(a3);
    if (!SafeRead::Readable(v8 + 522u, sizeof(uint32_t)) ||
        !SafeRead::Readable(static_cast<uintptr_t>(a4), 64u) ||
        (a5 != 0 && !SafeRead::Readable(static_cast<uintptr_t>(a5), 64u))) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }

    const uint32_t boneCount = *reinterpret_cast<const uint32_t*>(v8 + 522u);
    if (boneCount > 39u) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }

    alignas(16) float batch[39u * 16u];
    const auto* matA4 = reinterpret_cast<const float*>(static_cast<uintptr_t>(a4));
    const auto* matA5 = a5 ? reinterpret_cast<const float*>(static_cast<uintptr_t>(a5)) : nullptr;

    if (boneCount > 0u) {
        if (!SafeRead::Readable(v8 + 646u, static_cast<size_t>(boneCount) * 64u)) {
            return oUploadSubmeshBones(self, a2, a3, a4, a5);
        }
        for (uint32_t j = 0; j < boneCount; ++j) {
            const auto* srcBone = reinterpret_cast<const float*>(v8 + 646u + static_cast<uintptr_t>(j) * 64u);
            MulMat4SSE2(batch + static_cast<size_t>(j) * 16u, srcBone, matA4);
            if (matA5) {
                OverrideRow3WithA5SSE2(batch + static_cast<size_t>(j) * 16u, srcBone, matA5);
            }
        }
        setVsConstF(dev, 100, batch, static_cast<int>(boneCount * 4u));
        return static_cast<int>(v8);
    }

    if (!SafeRead::Readable(v8 + 4830u, 64u)) {
        return oUploadSubmeshBones(self, a2, a3, a4, a5);
    }
    const auto* singleBone = reinterpret_cast<const float*>(v8 + 4830u);
    MulMat4SSE2(batch, singleBone, matA4);
    if (matA5) {
        OverrideRow3WithA5SSE2(batch, singleBone, matA5);
    }
    std::memcpy(batch + 16, batch, 64u);
    std::memcpy(batch + 32, batch, 64u);
    std::memcpy(batch + 48, batch, 64u);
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
    if (modelA2 != 0 && SafeRead::Readable(static_cast<uintptr_t>(modelA2) + 260u, 452u)) {
        const auto base = static_cast<uintptr_t>(modelA2);
        const bool loaded = (*reinterpret_cast<const uint8_t*>(base + 264u) != 0u) ||
                            (*reinterpret_cast<const uint32_t*>(base + 260u) != 0u);
        if (loaded) {
            if (g_currentActorBoneLodMode == 2u || g_currentActorBoneLodMode == 1u) {
                if (g_profileCaptureActive) ++g_phaseCounters.boneEvalSkip;
                return;
            }
            const uint32_t kf = *reinterpret_cast<const uint32_t*>(base + 672u);
            const uint32_t f704 = *reinterpret_cast<const uint32_t*>(base + 704u);
            const uint32_t f708 = *reinterpret_cast<const uint32_t*>(base + 708u);
            const uint32_t slot = (static_cast<uint32_t>(modelA2) >> 6u) & (kBoneEvalCacheSize - 1u);
            BoneEvalCacheEntry& entry = g_boneEvalCache[slot];
            if (entry.model == modelA2 &&
                entry.keyframe672 == kf &&
                entry.flag704 == f704 &&
                entry.flag708 == f708 &&
                (g_frameCounter - entry.frame) <= 3u) {
                if (g_profileCaptureActive) ++g_phaseCounters.boneEvalSkip;
                return;
            }
            if (g_profileCaptureActive) ++g_phaseCounters.boneEvalRun;
            oEvalModelBones(self, modelA2);
            entry.model = modelA2;
            entry.keyframe672 = kf;
            entry.flag704 = f704;
            entry.flag708 = f708;
            entry.frame = g_frameCounter;
            return;
        }
    }
    if (g_profileCaptureActive) ++g_phaseCounters.boneEvalRun;
    oEvalModelBones(self, modelA2);
}

bool ShouldKeepVisibleActorValidated(bool isPriority, bool hasDist, float distSq) {
    if (isPriority) return true;
    if (g_lastFrameActors > 100u) {
        return g_renderedActorsThisFrame < 44u && (!hasDist || distSq <= kDistSq65m);
    }
    if (g_lastFrameActors > 70u) {
        return g_renderedActorsThisFrame < 64u && (!hasDist || distSq <= kDistSq85m);
    }
    if (g_lastFrameActors > 50u) {
        return g_renderedActorsThisFrame < 110u;
    }
    return true;
}

int __fastcall hkUpdateActorVisual(void* self, void*, char* actor) {
    if (!actor) {
        return oUpdateActorVisual(self, actor);
    }
    EnsureFrameGlobals();
    uint8_t mode = 0u;
    if (g_lastFrameActors > 35u) {
        const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
        if (SafeRead::Readable(pAddr, 588u)) {
            const bool isPriority = IsPriorityActorValidated(actor);
            if (!isPriority) {
                const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(actor);
                const bool has10000 = fnHasFlag && (fnHasFlag(actor, 0x10000) != 0);
                if (has10000) {
                    const bool wasRendered = WasRenderedLastFrame(actor);
                    const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
                    if (g_lastFrameActors > 50u && g_base && !wasRendered &&
                        reinterpret_cast<const int32_t*>(actor)[146] == 0 &&
                        SafeRead::Readable(pAddr + 1117u * 4u, 4u) &&
                        reinterpret_cast<const uint32_t*>(actor)[1117] != 0u) {
                        float distSq = 0.0f;
                        const bool hasDist = ComputeActorDistSqValidated(actor, distSq);
                        const uint32_t mask = (hasDist && distSq > kDistSq32m) ? 15u : 7u;
                        if ((phase & mask) != 0u) {
                            if (!fnHasFlag(actor, 128)) {
                                reinterpret_cast<t_AdvanceAnimClock75EE60>(g_base + kRvaAdvanceAnimClock75EE60)(
                                    reinterpret_cast<float*>(actor), -1);
                            }
                            if (g_profileCaptureActive) ++g_phaseCounters.animFullSkip;
                            return 1;
                        }
                    }
                    if (fnHasFlag(actor, 0x20000)) {
                        if (!fnHasFlag(actor, 4096)) {
                            mode = 2u;
                        } else if (g_lastFrameActors > 50u && !wasRendered) {
                            if ((phase & 7u) != 0u) {
                                mode = 2u;
                            }
                        } else {
                            float distSq = 0.0f;
                            if (ComputeActorDistSqValidated(actor, distSq) && distSq > kDistSq28m && (phase & 1u) != 0u) {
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
    if (!actor) {
        oRenderActor(self, actor);
        return;
    }
    const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
    if (!SafeRead::Readable(pAddr, 588u)) {
        oRenderActor(self, actor);
        return;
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
    EnsureFrameGlobals();
    const bool isPriority = IsPriorityActorValidated(actor);
    float distSq = 0.0f;
    const bool hasDist = (!isPriority) && ComputeActorDistSqValidated(actor, distSq);
    if (!ShouldKeepVisibleActorValidated(isPriority, hasDist, distSq)) {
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
    oRenderActor(self, actor);
    g_renderActorDistSq = prevDistSq;
    g_renderActorPriority = prevPriority;
    g_inRenderActor = prevInRender;
}

int __cdecl hkSpineTransform(void* actor) {
    if (g_lastFrameActors > 50u && actor) {
        EnsureFrameGlobals();
        if ((!g_localPosValid || actor != g_localPlayer) && !IsSelectedTargetActor(actor)) {
            float distSq = 0.0f;
            if (ComputeActorDistSq(actor, distSq) && distSq > kDistSq24m) {
                return 0;
            }
        }
    }
    return oSpineTransform(actor);
}

bool ShouldDrawSkillEffectSlotImpl(int slotIdx) {
    if (slotIdx < 0 || !g_base) return true;
    const uintptr_t offset = static_cast<uintptr_t>(slotIdx) * 136u;
    const uintptr_t flagsAddr = g_base + kRvaSkillEffectFlags + offset;
    if (!SafeRead::Readable(flagsAddr, sizeof(uint32_t))) return true;
    const uint32_t flags = *reinterpret_cast<const uint32_t*>(flagsAddr);
    if ((flags & 2u) != 0u) return true;
    if (g_lastFrameActors > 50u) {
        const uintptr_t posAddr = g_base + kRvaSkillEffectPosAlt + offset;
        if (!SafeRead::Readable(posAddr, 12)) return true;
        const float* pos = reinterpret_cast<const float*>(posAddr);
        if (pos[0] == 0.0f && pos[1] == 0.0f && pos[2] == 0.0f) {
            return true;
        }
        float distSq = 0.0f;
        if (ComputeDistSqToLocal(pos, distSq)) {
            if (distSq <= kDistSq22m) {
                ++g_skillEffectsThisFrame;
                return g_skillEffectsThisFrame <= 160u;
            }
            if (distSq <= kDistSq65m) {
                ++g_skillEffectsThisFrame;
                return g_skillEffectsThisFrame <= 120u;
            }
            return false;
        }
    }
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
    if (g_lastFrameActors > 25u) {
        const float* pos = nullptr;
        if (matrix4x4 && SafeRead::Readable(reinterpret_cast<uintptr_t>(matrix4x4 + 12), 12)) {
            pos = matrix4x4 + 12;
        }
        if ((!pos || (pos[0] == 0.0f && pos[1] == 0.0f && pos[2] == 0.0f)) &&
            emitter != 0 && SafeRead::Readable(static_cast<uintptr_t>(emitter) + 1256u, 12)) {
            pos = reinterpret_cast<const float*>(static_cast<uintptr_t>(emitter) + 1256u);
        }
        if (!pos || (pos[0] == 0.0f && pos[1] == 0.0f && pos[2] == 0.0f)) {
            return CallDrawParticleEmitter(emitter, a2, matrix4x4, a4);
        }
        ++g_particlesThisFrame;
        float distSq = 0.0f;
        if (ComputeDistSqToLocal(pos, distSq)) {
            if (g_lastFrameActors > 50u) {
                if (distSq <= kDistSq22m) {
                    if (g_particlesThisFrame > 160u) return 0;
                } else if (distSq <= kDistSq40m) {
                    if (g_particlesThisFrame > 100u) return 0;
                } else {
                    return 0;
                }
            } else if (distSq > kDistSq65m || (distSq > kDistSq28m && g_particlesThisFrame > 250u)) {
                return 0;
            }
        }
    }
    return CallDrawParticleEmitter(emitter, a2, matrix4x4, a4);
}

int __cdecl hkAzirangRefraction(int emitter) {
    if (g_lastFrameActors > 75u) {
        return 0;
    }
    const uint32_t maxGlobal = (g_lastFrameActors > 30u) ? 2u : (g_lastFrameActors > 10u ? 8u : 16u);
    const uint32_t maxPerEmitter = (g_lastFrameActors > 30u) ? 1u : (g_lastFrameActors > 10u ? 2u : 4u);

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
    // sub_8AB970 maps ShadowDetail=3 -> -1 (unlimited), ShadowDetail=2 -> 10, ShadowDetail=1 -> 1.
    if (detail != 0) {
        if (g_lastFrameActors > 80u) {
            return 0;
        }
        if (g_lastFrameActors > 40u) {
            detail = 0; // Local player shadow only
        } else if (g_lastFrameActors > 20u && (detail < 0 || detail > 1)) {
            detail = 1;
        }
    }
    return oRenderShadows(detail);
}

int __cdecl hkGetDynLightCount() {
    const int count = oGetDynLightCount();
    if (g_lastFrameActors > 60u && count > 1) {
        return 1;
    }
    if (g_lastFrameActors > 30u && count > 2) {
        return 2;
    }
    return count;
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
    if (!self || !SafeRead::Readable(reinterpret_cast<uintptr_t>(self), 392u)) {
        return oFindActor512FC0(self, a2, a3);
    }

    if (a2 == 0u || a2 == 15u) {
        const uintptr_t pMain = static_cast<uintptr_t>(self[1]);
        if (pMain && SafeRead::Readable(pMain, 588u)) {
            const auto* mainInt = reinterpret_cast<const int32_t*>(pMain);
            if (mainInt[146] == 15 && mainInt[2] == a3) {
                if (g_profileCaptureActive) ++g_phaseCounters.findActorHits;
                return reinterpret_cast<void*>(pMain);
            }
        }
    } else if (a2 == 9u) {
        return oFindActor512FC0(self, a2, a3);
    }

    if (a2 >= kActorBucketCount || a3 == -1) {
        return nullptr;
    }

    const uintptr_t vecFirst = static_cast<uintptr_t>(self[4u * a2 + 4u]);
    const uintptr_t vecLast = static_cast<uintptr_t>(self[4u * a2 + 5u]);
    if (vecFirst != 0u && vecLast > vecFirst && ((vecLast - vecFirst) & 3u) == 0u) {
        const uint32_t count = static_cast<uint32_t>((vecLast - vecFirst) >> 2u);
        uint32_t cap = 0u;
        ActorHashSlot* const slots = GetActorBucketSlots(a2, cap);
        if (!SafeRead::Readable(vecFirst, static_cast<size_t>(count) * 4u)) {
            return oFindActor512FC0(self, a2, a3);
        }
        if (count <= 16u || count > (cap * 3u) / 4u) {
            void* const* arr = reinterpret_cast<void* const*>(vecFirst);
            for (uint32_t i = 0; i < count; ++i) {
                void* const a = arr[i];
                if (a && SafeRead::Readable(reinterpret_cast<uintptr_t>(a), 588u)) {
                    const auto* ai = reinterpret_cast<const int32_t*>(a);
                    if (ai[146] == static_cast<int32_t>(a2) && ai[2] == a3) {
                        if (g_profileCaptureActive) ++g_phaseCounters.findActorHits;
                        return a;
                    }
                }
            }
        } else {
            void* const* arr = reinterpret_cast<void* const*>(vecFirst);
            ActorBucketMeta& meta = g_actorBucketMeta[a2];
            if (!meta.built || meta.mgr != self || meta.vecFirst != vecFirst ||
                meta.vecLast != vecLast || meta.gen != g_charMgrGen || meta.frame != g_frameCounter ||
                meta.firstActor != arr[0] || meta.lastActor != arr[count - 1u]) {
                std::memset(slots, 0, sizeof(ActorHashSlot) * cap);
                const uint32_t mask = cap - 1u;
                for (uint32_t i = 0; i < count; ++i) {
                    void* const a = arr[i];
                    if (a && SafeRead::Readable(reinterpret_cast<uintptr_t>(a), 588u)) {
                        const int32_t id = reinterpret_cast<const int32_t*>(a)[2];
                        const uint32_t h = (static_cast<uint32_t>(id) * 2654435761u) & mask;
                        for (uint32_t p = 0; p < cap; ++p) {
                            ActorHashSlot& dst = slots[(h + p) & mask];
                            if (!dst.actor) {
                                dst.id = id;
                                dst.actor = a;
                                break;
                            }
                        }
                    }
                }
                meta.mgr = self;
                meta.vecFirst = vecFirst;
                meta.vecLast = vecLast;
                meta.firstActor = arr[0];
                meta.lastActor = arr[count - 1u];
                meta.gen = g_charMgrGen;
                meta.frame = g_frameCounter;
                meta.built = true;
            }

            const uint32_t mask = cap - 1u;
            const uint32_t h = (static_cast<uint32_t>(a3) * 2654435761u) & mask;
            for (uint32_t p = 0; p < cap; ++p) {
                const ActorHashSlot& slot = slots[(h + p) & mask];
                if (!slot.actor) break;
                if (slot.id == a3 && SafeRead::Readable(reinterpret_cast<uintptr_t>(slot.actor), 588u)) {
                    const auto* ai = reinterpret_cast<const int32_t*>(slot.actor);
                    if (ai[146] == static_cast<int32_t>(a2) && ai[2] == a3) {
                        if (g_profileCaptureActive) ++g_phaseCounters.findActorHits;
                        return slot.actor;
                    }
                }
            }
        }
    }

    const uintptr_t cacheFirst = static_cast<uintptr_t>(self[4u * a2 + 52u]);
    const uintptr_t cacheLast = static_cast<uintptr_t>(self[4u * a2 + 53u]);
    if (cacheFirst != 0u && cacheLast > cacheFirst && ((cacheLast - cacheFirst) & 3u) == 0u) {
        const uint32_t cCount = static_cast<uint32_t>((cacheLast - cacheFirst) >> 2u);
        if (cCount >= 4096u || !SafeRead::Readable(cacheFirst, static_cast<size_t>(cCount) * 4u)) {
            ++g_charMgrGen;
            return oFindActor512FC0(self, a2, a3);
        }
        void* const* carr = reinterpret_cast<void* const*>(cacheFirst);
        for (uint32_t i = 0; i < cCount; ++i) {
            void* const a = carr[i];
            if (a && SafeRead::Readable(reinterpret_cast<uintptr_t>(a), 588u)) {
                const auto* ai = reinterpret_cast<const int32_t*>(a);
                if (ai[146] == static_cast<int32_t>(a2) && ai[2] == a3) {
                    ++g_charMgrGen;
                    return oFindActor512FC0(self, a2, a3);
                }
            }
        }
    }
    return nullptr;
}

uint32_t __cdecl hkCleanMagicEff7704E0() {
    if (!g_base) return oCleanMagicEff7704E0();
    const uint32_t v4 = *reinterpret_cast<const uint32_t*>(g_base + kRvaMagicEffCount);
    if (v4 == 0u) return 0u;
    const int* const v5 = reinterpret_cast<const int*>(g_base + kRvaMagicEffArr);
    if (v5[89] != -1 && v5[88] != -1) {
        int* const charMgr = *reinterpret_cast<int* const*>(g_base + kRvaCharMgrPtr);
        void* const v2 = charMgr ? hkFindActor512FC0(charMgr, nullptr, static_cast<uint32_t>(v5[88]), v5[89]) : nullptr;
        if (v2) {
            if (SafeRead::Readable(reinterpret_cast<uintptr_t>(v2), sizeof(uintptr_t))) {
                const uintptr_t vt = *reinterpret_cast<const uintptr_t*>(v2);
                if (vt && SafeRead::Readable(vt + 60u, sizeof(uintptr_t))) {
                    using t_Vt60 = int(__thiscall*)(void*, int);
                    const auto fnVt60 = *reinterpret_cast<const t_Vt60*>(vt + 60u);
                    if (fnVt60 && fnVt60(v2, 0x20000) != 0) {
                        const auto getEffMgr = reinterpret_cast<t_GetActorEffMgr>(g_base + kRvaGetActorEffMgr);
                        const auto clearActorEff = reinterpret_cast<t_ClearActorEff>(g_base + kRvaClearActorEff);
                        int* const v1 = getEffMgr(v2);
                        clearActorEff(v1);
                    }
                }
            }
        } else {
            const auto stopMagicEff = reinterpret_cast<t_StopMagicEff>(g_base + kRvaStopMagicEff);
            stopMagicEff(v5[85], 0.0f);
        }
    }
    return v4;
}

int __fastcall hkShouldSkipVisualEffect77A200(void** self, void*) {
    if (!self) return 1;
    if (oShouldSkipVisualEffect77A200(self) != 0) return 1;
    if (g_lastFrameActors > 50u) {
        const void* attacker = self[1];
        const void* target = self[2];
        EnsureFrameGlobals();
        if ((g_localPosValid && (attacker == g_localPlayer || target == g_localPlayer)) ||
            IsSelectedTargetActor(attacker) || IsSelectedTargetActor(target) ||
            WasRenderedLastFrame(attacker) || WasRenderedLastFrame(target)) {
            return 0;
        }
        float distSq = 0.0f;
        if (!ComputeActorDistSq(attacker, distSq) || distSq > kDistSq24m) {
            if (g_profileCaptureActive) ++g_phaseCounters.effEvtSkip;
            return 1;
        }
    }
    return 0;
}

int __fastcall hkShouldSkipTargetEffect77A260(void** self, void*) {
    if (!self) return 1;
    if (oShouldSkipTargetEffect77A260(self) != 0) return 1;
    if (g_lastFrameActors > 50u) {
        const void* attacker = self[1];
        const void* target = self[2];
        EnsureFrameGlobals();
        if ((g_localPosValid && (attacker == g_localPlayer || target == g_localPlayer)) ||
            IsSelectedTargetActor(attacker) || IsSelectedTargetActor(target) ||
            WasRenderedLastFrame(attacker) || WasRenderedLastFrame(target)) {
            return 0;
        }
        float distSq = 0.0f;
        if (!ComputeActorDistSq(target, distSq) || distSq > kDistSq24m) {
            if (g_profileCaptureActive) ++g_phaseCounters.effEvtSkip;
            return 1;
        }
    }
    return 0;
}

void __fastcall hkDispatchEffectEvent782070(void* self, void*, uint32_t* src) {
    if (g_lastFrameActors > 50u && g_base && src && SafeRead::Readable(reinterpret_cast<uintptr_t>(src), 24u)) {
        const uint32_t eventKind = src[0];
        const uint32_t param = src[1];
        bool purelyVisual = false;
        bool cullIfBothUnrenderedFar = false;
        switch (eventKind) {
        case 1u: {
            const uint32_t v2 = (param & 0xF000u) >> 12;
            const uint32_t v4 = (param & 0xFF0u) >> 4;
            purelyVisual = (v2 == 0u && v4 != 0x1Eu) || (v2 == 1u);
            break;
        }
        case 2u: {
            const uint32_t v3 = (param & 0xF0u) >> 4;
            purelyVisual = (v3 != 5u && v3 != 6u);
            break;
        }
        case 3u: {
            const uint32_t v9 = (param & 0xF0u) >> 4;
            purelyVisual = (v9 != 5u);
            break;
        }
        case 4u: {
            const uint32_t v9 = (param & 0xF0u) >> 4;
            purelyVisual = (v9 != 5u && v9 != 6u);
            cullIfBothUnrenderedFar = (v9 == 5u || v9 == 6u);
            break;
        }
        case 5u:
        case 6u: {
            const uint32_t sub = param & 0xFu;
            purelyVisual = (sub < 3u || sub >= 6u);
            break;
        }
        case 7u: {
            const uint32_t sub = param & 0xFFu;
            purelyVisual = (sub < 7u || sub >= 14u);
            break;
        }
        case 8u: {
            const uint32_t v5 = (param & 0xF0u) >> 4;
            purelyVisual = (v5 != 1u);
            break;
        }
        default:
            // Preserve cases 9, 0xA, 0xB and any unknown gameplay/state event.
            purelyVisual = false;
            break;
        }

        if ((purelyVisual || cullIfBothUnrenderedFar) && SafeRead::Readable(g_base + kRvaCharMgrPtr, sizeof(int*))) {
            int* const charMgr = *reinterpret_cast<int* const*>(g_base + kRvaCharMgrPtr);
            if (charMgr) {
                void* const attacker = hkFindActor512FC0(charMgr, nullptr, src[2], static_cast<int>(src[3]));
                if (!attacker) {
                    return;
                }
                void* const target = hkFindActor512FC0(charMgr, nullptr, src[4], static_cast<int>(src[5]));
                EnsureFrameGlobals();
                const bool keepPriority =
                    (g_localPosValid && (attacker == g_localPlayer || target == g_localPlayer)) ||
                    IsSelectedTargetActor(attacker) || IsSelectedTargetActor(target) ||
                    WasRenderedLastFrame(attacker) || WasRenderedLastFrame(target);
                if (!keepPriority) {
                    float distSq = 0.0f;
                    if (cullIfBothUnrenderedFar) {
                        if (ComputeActorDistSq(attacker, distSq) && distSq > kDistSq28m) {
                            if (g_profileCaptureActive) ++g_phaseCounters.effEvtSkip;
                            return;
                        }
                    } else if (!GetActorFlag(attacker, 4096) || !GetActorFlag(attacker, 0x20000) ||
                               !ComputeActorDistSq(attacker, distSq) || distSq > kDistSq24m) {
                        if (g_profileCaptureActive) ++g_phaseCounters.effEvtSkip;
                        return;
                    }
                }
            }
        }
    }
    oDispatchEffectEvent782070(self, src);
}

void __fastcall hkPlates1Actor515410(void* self, void*, char* actor) {
    if (actor && g_lastFrameActors > 50u && SafeRead::Readable(reinterpret_cast<uintptr_t>(actor), 588u)) {
        EnsureFrameGlobals();
        if (!IsPriorityActorValidated(actor)) {
            if (!WasRenderedLastFrame(actor) || g_nameplatesThisFrame >= 20u) {
                return;
            }
            float distSq = 0.0f;
            if (ComputeActorDistSqValidated(actor, distSq) && distSq > kDistSq28m) {
                return;
            }
        }
    }
    oPlates1Actor515410(self, actor);
}

void __fastcall hkPlates2Actor5157D0(void* self, void*, void* actor) {
    if (actor && g_lastFrameActors > 50u && SafeRead::Readable(reinterpret_cast<uintptr_t>(actor), 588u)) {
        EnsureFrameGlobals();
        if (!IsPriorityActorValidated(actor)) {
            if (!WasRenderedLastFrame(actor) || g_plates2ThisFrame >= 20u) {
                return;
            }
            float distSq = 0.0f;
            if (ComputeActorDistSqValidated(actor, distSq) && distSq > kDistSq28m) {
                return;
            }
            ++g_plates2ThisFrame;
        }
    }
    oPlates2Actor5157D0(self, actor);
}

int __fastcall hkActorVisStep513B50(int* self, void*, char a2, void** a3) {
    if (g_lastFrameActors > 50u && a2 == 0 && a3 &&
        SafeRead::Readable(reinterpret_cast<uintptr_t>(a3), sizeof(void*))) {
        void** const iterPtr = reinterpret_cast<void**>(*a3);
        void* const actor = (iterPtr && SafeRead::Readable(reinterpret_cast<uintptr_t>(iterPtr), sizeof(void*)))
                                ? *iterPtr
                                : nullptr;
        const uintptr_t pAddr = reinterpret_cast<uintptr_t>(actor);
        if (actor && SafeRead::Readable(pAddr, 588u)) {
            EnsureFrameGlobals();
            if (!IsPriorityActorValidated(actor) && !WasRenderedLastFrame(actor)) {
                float distSq = 0.0f;
                if (ComputeActorDistSqValidated(actor, distSq) && distSq < kDistSq75m) {
                    const t_HasFlag fnHasFlag = ResolveActorFlagFnValidated(actor);
                    if (fnHasFlag && fnHasFlag(actor, 0x10000) && fnHasFlag(actor, 0x20000) &&
                        fnHasFlag(actor, static_cast<int>(0x80000000u))) {
                        const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
                        const bool skip = (distSq > kDistSq28m) ? ((phase & 7u) != 0u)
                                                                : (!fnHasFlag(actor, 4096) && (phase & 3u) != 0u);
                        if (skip) {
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
        EnsureFrameGlobals();
        const bool isPriority = (g_localPosValid && self == g_localPlayer) || IsSelectedTargetActor(self);
        if (!isPriority && !WasRenderedLastFrame(self)) {
            const uintptr_t pAddr = reinterpret_cast<uintptr_t>(self);
            if (SafeRead::Readable(pAddr + 1117u * 4u, 4u) &&
                reinterpret_cast<const uint32_t*>(self)[1117] != 0u) {
                const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
                if ((phase & 7u) != 0u) {
                    if (GetActorFlag(self, 128)) {
                        return 0;
                    }
                    reinterpret_cast<t_AdvanceAnimClock75EE60>(g_base + kRvaAdvanceAnimClock75EE60)(self, a2);
                    if (g_profileCaptureActive) ++g_phaseCounters.animFullSkip;
                    return 0;
                }
            }
        }
    }
    return oAnimNeedFull440130(self, a2);
}

int __fastcall hkActorVisCheck75F490(char* self, void*) {
    if (!self) {
        return 0;
    }
    EnsureFrameGlobals();
    const bool isPriority = (g_localPosValid && self == g_localPlayer) || IsSelectedTargetActor(self);
    float distSq = 0.0f;
    const bool hasDist = (!isPriority) && ComputeActorDistSq(self, distSq);
    uint32_t cd = 150u;
    if (!isPriority && g_lastFrameActors > 50u && hasDist) {
        cd = (distSq <= kDistSq32m) ? 200u : (distSq <= kDistSq65m ? 350u : 600u);
    }
    const uintptr_t addr = reinterpret_cast<uintptr_t>(self);
    if (SafeRead::Readable(addr + 244u, 4u)) {
        const uint32_t lastTime = *reinterpret_cast<const uint32_t*>(addr + 244u);
        if (g_frameTimeMs >= lastTime && (g_frameTimeMs - lastTime) <= cd) {
            return 0;
        }
    }
    const bool prevSkip = g_inVisCheckSkipLos;
    g_inVisCheckSkipLos = (!isPriority && g_lastFrameActors > 50u && hasDist && distSq > kDistSq32m);
    const int res = oActorVisCheck75F490(self);
    g_inVisCheckSkipLos = prevSkip;
    return res;
}

uint32_t __fastcall hkActorLosCheck442BF0(void* self, void*) {
    if (self && g_lastFrameActors > 50u) {
        EnsureFrameGlobals();
        if ((!g_localPosValid || self != g_localPlayer) && !IsSelectedTargetActor(self)) {
            const uintptr_t addr = reinterpret_cast<uintptr_t>(self);
            float distSq = 0.0f;
            if (ComputeActorDistSq(self, distSq) && distSq > kDistSq32m) {
                if (SafeRead::Readable(addr + 796u, 4u)) {
                    *reinterpret_cast<uint32_t*>(addr + 796u) = 0u;
                }
                if (g_profileCaptureActive) ++g_phaseCounters.losSkip;
                return 0u;
            }
            if (GetActorFlag(self, 4096) && SafeRead::Readable(addr + 800u, 4u)) {
                const uint32_t lastTime = *reinterpret_cast<const uint32_t*>(addr + 800u);
                if (g_frameTimeMs >= lastTime && (g_frameTimeMs - lastTime) < 1000u) {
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
    } else {
        *reinterpret_cast<uint32_t*>(submesh + 5147u) =
            static_cast<uint32_t>(static_cast<int64_t>(static_cast<double>(gradeA4) * 4294967296.0 * 0.09090909361839294));
    }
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
    }
    oApplySubmeshMat(a1, a2, a3, a4);
}

void __fastcall hkResetModelMat(void* self, void*, int model) {
    ScopedDepthTimer timer(g_matTimerDepth, g_phaseCounters.matCycles);
    g_last9122A0Model = 0;
    if (!model || !SafeRead::Readable(static_cast<uintptr_t>(model) + 532u, 8u)) {
        oResetModelMat(self, model);
        return;
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(model);
    const uint32_t count = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
    if (count == 0u) {
        return;
    }
    const uintptr_t base = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
    if (!base) {
        oResetModelMat(self, model);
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
    }

    ScopedDepthTimer timer(g_matTimerDepth, g_phaseCounters.matCycles);
    if (!a2 || !source || !SafeRead::Readable(static_cast<uintptr_t>(a2) + 532u, 8u)) {
        return oApplyMatByName(a1, a2, source, a4);
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(a2);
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

    g_last9122A0Model = a2;
    g_last9122A0A1 = a1;
    g_last9122A0A3 = a3;
    g_last9122A0A4 = a4;
    g_last9122A0A5 = a5;
}

int* __fastcall hkApplyEquipMat911D80(void* self, void*, int a2, int a3, int a4) {
    ScopedDepthTimer timer(g_matTimerDepth, g_phaseCounters.matCycles);
    g_last9122A0Model = 0;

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
    if (a4 <= 0 || a2 <= 0 || !a1 || !a3) {
        return 0;
    }
    const uintptr_t pA1 = reinterpret_cast<uintptr_t>(a1);
    const uintptr_t pA3 = static_cast<uintptr_t>(a3);
    if (!SafeRead::Readable(pA1, 8u) || !SafeRead::Readable(pA3, 8u)) {
        return oLinkModelBones(a1, a2, a3, a4);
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
    if (!boneName || !modelA2 || !SafeRead::Readable(static_cast<uintptr_t>(modelA2) + 532u, 8u)) {
        return oSetBoneOverrideMat(boneName, modelA2, mat);
    }
    const uintptr_t modelAddr = static_cast<uintptr_t>(modelA2);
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
    const uintptr_t modelAddr = static_cast<uintptr_t>(a3);
    if (!SafeRead::Readable(modelAddr + 532u, 8u)) {
        return oPlayerBoneCopy(self, a2, a3, a4);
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
                for (uint32_t k = 0; k < boneCount; ++k) {
                    Copy64SSE2(static_cast<uint8_t*>(slotArr[k]) + 64u * j,
                               reinterpret_cast<const void*>(v9 + 646u + (k << 6)));
                }
            } else {
                for (uint32_t k = 0; k < boneCount; ++k) {
                    Copy64SSE2(reinterpret_cast<void*>(v9 + 646u + (k << 6)),
                               static_cast<const uint8_t*>(slotArr[k]) + 64u * j);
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
                EnsureFrameGlobals();
                const bool isPriority = (g_localPosValid && player == g_localPlayer) || IsSelectedTargetActor(player);
                if (!isPriority) {
                    const uintptr_t pAddr = reinterpret_cast<uintptr_t>(player);
                    if (SafeRead::Readable(pAddr + 1117u * 4u, 4u) &&
                        reinterpret_cast<const uint32_t*>(player)[1117] != 0u) {
                        const uint32_t phase = static_cast<uint32_t>(pAddr >> 5u) + g_frameCounter;
                        if (!GetActorFlag(player, 4096) ||
                            (g_lastFrameActors > 50u && !WasRenderedLastFrame(player) && (phase & 7u) != 0u)) {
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
    return oPlayerPreAnim(self);
}

void __fastcall hkMeshDraw918280(void* self, void*, void* a2, float* a3, float a4, float a5, int a6, int a7) {
    ScopedPhaseTimer timer(g_phaseCounters.meshDrawCycles);
    if (g_inRenderActor && !g_renderActorPriority && g_lastFrameActors > 50u &&
        g_renderActorDistSq > kDistSq20m && a2 != nullptr) {
        const uintptr_t modelAddr = reinterpret_cast<uintptr_t>(a2);
        if (SafeRead::Readable(modelAddr + 532u, 8u)) {
            const uint32_t count = *reinterpret_cast<const uint32_t*>(modelAddr + 532u);
            const uintptr_t base = *reinterpret_cast<const uintptr_t*>(modelAddr + 536u);
            if (count > 0u && count <= 64u && base != 0u &&
                SafeRead::Readable(base, static_cast<size_t>(count) * 5803u)) {
                uintptr_t mats[64]{};
                uint32_t saved188[64]{};
                uint32_t n = 0u;
                for (uint32_t i = 0; i < count; ++i) {
                    const uintptr_t mat = *reinterpret_cast<const uintptr_t*>(base + 5803u * static_cast<uintptr_t>(i) + 5455u);
                    if (mat != 0u && SafeRead::Readable(mat + 188u, 4u)) {
                        const uint32_t val = *reinterpret_cast<const uint32_t*>(mat + 188u);
                        if (val != 0u) {
                            mats[n] = mat;
                            saved188[n] = val;
                            ++n;
                            *reinterpret_cast<uint32_t*>(mat + 188u) = 0u;
                            if (g_profileCaptureActive) ++g_phaseCounters.pass2Skip;
                        }
                    }
                }
                oMeshDraw918280(self, a2, a3, a4, a5, a6, a7);
                for (int k = static_cast<int>(n) - 1; k >= 0; --k) {
                    *reinterpret_cast<uint32_t*>(mats[k] + 188u) = saved188[k];
                }
                return;
            }
        }
    }
    oMeshDraw918280(self, a2, a3, a4, a5, a6, a7);
}

void __fastcall hkGlowQueuePush(void* self, void*, void* src) {
    ScopedPhaseTimer timer(g_phaseCounters.glowQueueCycles);
    if (g_inRenderActor && !g_renderActorPriority && g_lastFrameActors > 50u &&
        (g_renderActorDistSq > kDistSq20m || g_glowQueuesThisFrame >= 20u)) {
        return;
    }
    ++g_glowQueuesThisFrame;
    if (g_profileCaptureActive) ++g_phaseCounters.glowQueueCalls;
    oGlowQueuePush(self, src);
}

BOOL __fastcall hkShouldRenderPart454450(void* self, void*, uint8_t partIdx) {
    if (g_inRenderActor && !g_renderActorPriority && g_lastFrameActors > 50u &&
        g_renderActorDistSq > kDistSq24m && (partIdx == 8u || partIdx == 9u)) {
        return FALSE;
    }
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

} // namespace

void Init() {
    if (g_initialized) return;
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_base) return;

    InstallHook(g_base, kRvaUpdateActorVisual, reinterpret_cast<void*>(&hkUpdateActorVisual), &oUpdateActorVisual);
    InstallHook(g_base, kRvaRenderActor, reinterpret_cast<void*>(&hkRenderActor), &oRenderActor);
    InstallHook(g_base, kRvaDrawPlayerNameplateEntry, reinterpret_cast<void*>(&hkDrawPlayerNameplateEntry), &oDrawPlayerNameplateEntry);
    InstallHook(g_base, kRvaDrawParticleEmitter, reinterpret_cast<void*>(&hkDrawParticleEmitter), &oDrawParticleEmitter);
    InstallHook(g_base, kRvaAzirangRefraction, reinterpret_cast<void*>(&hkAzirangRefraction), &oAzirangRefraction);
    InstallHook(g_base, kRvaRenderShadows, reinterpret_cast<void*>(&hkRenderShadows), &oRenderShadows);
    InstallHook(g_base, kRvaGetDynLightCount, reinterpret_cast<void*>(&hkGetDynLightCount), &oGetDynLightCount);
    InstallHook(g_base, kRvaDrawPlayerNameplate, reinterpret_cast<void*>(&hkDrawPlayerNameplate), &oDrawPlayerNameplate);
    InstallHook(g_base, kRvaFontDraw, reinterpret_cast<void*>(&hkFontDraw), &oFontDraw);
    InstallHook(g_base, kRvaSpineTransform, reinterpret_cast<void*>(&hkSpineTransform), &oSpineTransform);
    InstallHook(g_base, kRvaUploadSubmeshBones, reinterpret_cast<void*>(&hkUploadSubmeshBones), &oUploadSubmeshBones);
    InstallHook(g_base, kRvaEvalModelBones, reinterpret_cast<void*>(&hkEvalModelBones), &oEvalModelBones);
#if defined(_M_IX86)
    InstallHook(g_base, kRvaRenderSkillEffectSlot, reinterpret_cast<void*>(&hkRenderSkillEffectSlot), &oRenderSkillEffectSlot);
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

    InstallHook(g_base, kRvaFindActor512FC0, reinterpret_cast<void*>(&hkFindActor512FC0), &oFindActor512FC0);
    InstallHook(g_base, kRvaCleanMagicEff7704E0, reinterpret_cast<void*>(&hkCleanMagicEff7704E0), &oCleanMagicEff7704E0);
    InstallHook(g_base, kRvaShouldSkipVisualEffect77A200, reinterpret_cast<void*>(&hkShouldSkipVisualEffect77A200), &oShouldSkipVisualEffect77A200);
    InstallHook(g_base, kRvaActorVisCheck75F490, reinterpret_cast<void*>(&hkActorVisCheck75F490), &oActorVisCheck75F490);
    InstallHook(g_base, kRvaActorLosCheck442BF0, reinterpret_cast<void*>(&hkActorLosCheck442BF0), &oActorLosCheck442BF0);
    InstallHook(g_base, kRvaRayLos5C3370, reinterpret_cast<void*>(&hkRayLos5C3370), &oRayLos5C3370);
    InstallHook(g_base, kRvaDispatchEffectEvent782070, reinterpret_cast<void*>(&hkDispatchEffectEvent782070), &oDispatchEffectEvent782070);
    InstallHook(g_base, kRvaActorVisStep513B50, reinterpret_cast<void*>(&hkActorVisStep513B50), &oActorVisStep513B50);
    InstallHook(g_base, kRvaPlates1Actor515410, reinterpret_cast<void*>(&hkPlates1Actor515410), &oPlates1Actor515410);
    InstallHook(g_base, kRvaPlates2Actor5157D0, reinterpret_cast<void*>(&hkPlates2Actor5157D0), &oPlates2Actor5157D0);
    InstallHook(g_base, kRvaAnimNeedFull440130, reinterpret_cast<void*>(&hkAnimNeedFull440130), &oAnimNeedFull440130);
    InstallHook(g_base, kRvaShouldSkipTargetEffect77A260, reinterpret_cast<void*>(&hkShouldSkipTargetEffect77A260), &oShouldSkipTargetEffect77A260);
    InstallHook(g_base, kRvaShouldRenderPart454450, reinterpret_cast<void*>(&hkShouldRenderPart454450), &oShouldRenderPart454450);

    g_initialized = true;
}

void Shutdown() {
    if (!g_initialized) return;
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
                              kRvaShouldRenderPart454450}) {
            MH_DisableHook(reinterpret_cast<void*>(g_base + rva));
        }
#if defined(_M_IX86)
        MH_DisableHook(reinterpret_cast<void*>(g_base + kRvaRenderSkillEffectSlot));
#endif
    }
    ClearRun13Caches();
    g_plates2ThisFrame = 0u;
    g_sceneScaleCrowdActive = false;
    g_cachedBoneMgrSelf = nullptr;
    g_cachedD3DDev = 0;
    g_cachedSetVsConstF = nullptr;
    g_initialized = false;
}

void OnPresent() {
    ++g_frameCounter;
    std::memcpy(g_prevRenderedSet, g_currRenderedSet, sizeof(g_currRenderedSet));
    std::memset(g_currRenderedSet, 0, sizeof(g_currRenderedSet));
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
    g_renderActorPriority = false;
    g_renderActorDistSq = 0.0f;
    g_glowQueuesThisFrame = 0u;
    g_plates2ThisFrame = 0u;
    g_frameGlobalsReady = false;
    g_localPlayer = nullptr;
    g_localPosValid = false;
    g_targetMgr = nullptr;
    g_targetMgrValid = false;
    g_cachedBoneMgrSelf = nullptr;
    g_cachedD3DDev = 0;
    g_cachedSetVsConstF = nullptr;
    g_last9122A0Model = 0;
    g_matCaptureActive = false;
    g_capture9122A0Active = false;
    g_capture911D80Active = false;
    g_in9122A0FastCall = false;
    g_matTimerDepth = 0;
}

void SetProfileCaptureActive(bool active) {
    g_profileCaptureActive = active;
}

void QueryPhaseCounters(RfPhaseCounters& out) {
    out = g_phaseCounters;
    out.safeReadQueries = SafeRead::TotalQueries().load(std::memory_order_relaxed);
    out.safeReadEvictions = SafeRead::TotalEvictions().load(std::memory_order_relaxed);
}

float GetRecommendedSceneRenderScale() {
    return g_sceneScaleCrowdActive ? 0.75f : 1.0f;
}

} // namespace WarRenderOptimizer
} // namespace NativeFix
