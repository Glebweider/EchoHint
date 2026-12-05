#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>

namespace Platform {
	// Инкапсулирует DirectX 11, DXGI SwapChain и DirectComposition.
	// DirectComposition нужен для того, чтобы фон окна был по-настоящему прозрачным (альфа-канал на уровне GPU).
	struct Dx11Renderer {
		ID3D11Device* device = nullptr;
		ID3D11DeviceContext* context = nullptr;
		IDXGISwapChain1* swapChain = nullptr;
		ID3D11RenderTargetView* renderTarget = nullptr;
		IDCompositionDevice* dcompDevice = nullptr;
		IDCompositionTarget* dcompTarget = nullptr;
		IDCompositionVisual* dcompVisual = nullptr;

		bool Initialize(HWND targetWindow);
		void Shutdown();

		// Очищает буфер полностью прозрачным цветом и готовит его к отрисовке ImGui.
		void ClearTransparent();

		// Отправляет готовый кадр на экран (с вертикальной синхронизацией).
		void Present();
	};
} // namespace Platform
