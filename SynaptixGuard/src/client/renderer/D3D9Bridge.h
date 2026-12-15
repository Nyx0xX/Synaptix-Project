#pragma once

#include "renderer/FrontendResources9.h"
#include <d3d9.h>
#include <cstdint>
#include <string>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;

namespace Synaptix::Client::Renderer {

struct BridgeOptions {
    bool enableDebugLayer = false;
    bool simulateProbeFailure = false;
    int forcePresentInterval = -1;
    UnimplementedCallback unimplementedLog = nullptr;
    void (*diagnosticsLog)(const char* message) = nullptr;
};

struct BridgeCrowdInstance {
    D3DMATRIX world{};
    uint32_t boneOffset = 0;
    uint32_t boneCount = 0;
    D3DCOLOR tintArgb = 0xFFFFFFFFu;
    uint32_t flags = 0;
};

struct BridgeCrowdMeshPacket {
    IDirect3DVertexBuffer9* vertexBuffer = nullptr;
    IDirect3DIndexBuffer9* indexBuffer = nullptr;
    IDirect3DBaseTexture9* textures[4]{};
    UINT vertexStride = 0;
    UINT vertexOffset = 0;
    INT baseVertexIndex = 0;
    UINT startIndex = 0;
    UINT primCount = 0;
    DWORD fvf = 0;
    IDirect3DVertexDeclaration9* vertexDecl = nullptr;
    bool indexIs32Bit = false;
    bool alphaBlend = false;
    bool alphaTest = false;
    BYTE alphaRef = 0;
};

IDirect3D9* CreateDirect3D9(UINT sdkVersion,
                            const BridgeOptions& options = {},
                            std::string* outDiagnosticInfo = nullptr);

bool QueryBridgePerfCounters(IDirect3DDevice9* device, Synaptix::Renderer::RendererPerfCounters& outCounters);
bool ResetBridgePerfCounters(IDirect3DDevice9* device);
bool SetBridgeCaptureTimingEnabled(IDirect3DDevice9* device, bool enabled);
void SetBridgeInImGuiPass(IDirect3DDevice9* device, bool inPass);
void AddBridgeImGuiCycles(IDirect3DDevice9* device, uint64_t cycles);
void BeginBridge3DSceneScale(IDirect3DDevice9* device, float scale);
void ResolveBridge3DSceneScale(IDirect3DDevice9* device);
float GetBridge3DSceneScale(IDirect3DDevice9* device);
bool GetBridgeBackBufferSize(IDirect3DDevice9* device, uint32_t& outWidth, uint32_t& outHeight);

void SetBridgeForceAnisotropic16x(IDirect3DDevice9* device, bool enabled);
void PrewarmBridgeShaders(IDirect3DDevice9* device);

bool QueryBridgeD3D11Handles(IDirect3DDevice9* device,
                              ID3D11Device** outDevice,
                              ID3D11DeviceContext** outContext,
                              ID3D11RenderTargetView** outBackBufferRtv);
void BeginBridgeImGuiDX11Pass(IDirect3DDevice9* device);
void EndBridgeImGuiDX11Pass(IDirect3DDevice9* device);

void SetBridgeCommandRingEnabled(IDirect3DDevice9* device, bool enabled);
bool IsBridgeCommandRingEnabled(IDirect3DDevice9* device);
void DrainBridgeCommandRing(IDirect3DDevice9* device);
void BeginBridgeCrowdPass(IDirect3DDevice9* device);
void EndBridgeCrowdPass(IDirect3DDevice9* device);

uint32_t UploadBridgeCrowdBones(IDirect3DDevice9* device, const D3DMATRIX* matrices, uint32_t matrixCount);
void ResetBridgeCrowdBones(IDirect3DDevice9* device);
bool SubmitBridgeCrowdBatch(IDirect3DDevice9* device,
                            const BridgeCrowdMeshPacket& packet,
                            const BridgeCrowdInstance* instances,
                            uint32_t instanceCount);

void*  ResolveBridgeDirectCrowdHandle(IDirect3DDevice9* device);
float* AcquireBridgeDirectCrowdBonePtr(void* handle, uint32_t vec4Count, uint32_t* outBoneOffset = nullptr);
void   CommitBridgeDirectCrowdBoneForD3D9(void* handle, uint32_t boneOffset, uint32_t vec4Count);

struct BridgeImGuiDrawCmd {
    float clipRect[4];
    IDirect3DTexture9* tex9;
    uint32_t elemCount;
    uint32_t idxOffset;
    int32_t vtxOffset;
};

struct BridgeImGuiDrawList {
    const void* vtxData;
    uint32_t vtxCount;
    const uint16_t* idxData;
    uint32_t idxCount;
    const BridgeImGuiDrawCmd* cmds;
    uint32_t cmdCount;
};

struct BridgeImGuiDrawData {
    float displayPosX;
    float displayPosY;
    float displaySizeX;
    float displaySizeY;
    const BridgeImGuiDrawList* lists;
    uint32_t listCount;
};

bool RenderBridgeImGuiDrawDataFast(IDirect3DDevice9* device, const BridgeImGuiDrawData* data);

} // namespace Synaptix::Client::Renderer
