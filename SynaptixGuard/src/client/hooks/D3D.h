#pragma once
#include "core/Globals.h"
#include <d3d9.h>

struct ImDrawData;

namespace Hooks {
namespace D3D {
extern IDirect3DDevice9 *g_pd3dDevice; // [NEW] Global Device Access
void Init(); // Handles hooking
IDirect3D9 *APIENTRY hkDirect3DCreate9(UINT SDKVersion);
HRESULT APIENTRY hkCreateDevice(IDirect3D9 *pD3D, UINT Adapter,
                                D3DDEVTYPE DeviceType, HWND hFocusWindow,
                                DWORD BehaviorFlags,
                                D3DPRESENT_PARAMETERS *pPresentationParameters,
                                IDirect3DDevice9 **ppReturnedDeviceInterface);
HRESULT APIENTRY hkEndScene(IDirect3DDevice9 *pDevice);
HRESULT APIENTRY hkReset(IDirect3DDevice9 *pDevice,
                         D3DPRESENT_PARAMETERS *pPresentationParameters);
void OnBeforeUIFlipRender();
int GetViewportWidth();
int GetViewportHeight();
bool IsD3D11Active();
void RenderImGuiDrawData(ImDrawData *drawData);
} // namespace D3D
} // namespace Hooks
