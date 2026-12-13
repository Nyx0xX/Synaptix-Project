#pragma once

#include "renderer/FrontendResources9.h"
#include <d3d9.h>
#include <string>

namespace Synaptix::Client::Renderer {

struct BridgeOptions {
    bool enableDebugLayer = false;
    bool simulateProbeFailure = false;
    int forcePresentInterval = -1;
    UnimplementedCallback unimplementedLog = nullptr;
    void (*diagnosticsLog)(const char* message) = nullptr;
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

} // namespace Synaptix::Client::Renderer
