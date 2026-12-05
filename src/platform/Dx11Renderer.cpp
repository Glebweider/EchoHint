#include "platform/Dx11Renderer.h"
#include "core/Log.h"
#include <wrl/client.h>

namespace Platform {
	using Microsoft::WRL::ComPtr;

	bool Dx11Renderer::Initialize(HWND targetWindow) {
		HRESULT hr = D3D11CreateDevice(
			nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
			D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
			D3D11_SDK_VERSION, &device, nullptr, &context
		);
		if (FAILED(hr))
			return false;

		ComPtr<IDXGIDevice> dxgiDevice;
		ComPtr<IDXGIAdapter> adapter;
		ComPtr<IDXGIFactory2> factory;

		if (FAILED(device->QueryInterface(IID_PPV_ARGS(dxgiDevice.GetAddressOf()))) ||
			FAILED(dxgiDevice->GetAdapter(adapter.GetAddressOf())) ||
			FAILED(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf()))))
			return false;


		RECT rc{};
		if (!GetClientRect(targetWindow, &rc))
			return false;

		DXGI_SWAP_CHAIN_DESC1 scd{};
		scd.Width = static_cast<UINT>(rc.right - rc.left);
		scd.Height = static_cast<UINT>(rc.bottom - rc.top);
		scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		scd.BufferCount = 2;
		scd.SampleDesc.Count = 1;
		scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
		scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

		if (FAILED(factory->CreateSwapChainForComposition(device, &scd, nullptr, &swapChain)))
			return false;

		if (FAILED(DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&dcompDevice))) ||
			FAILED(dcompDevice->CreateTargetForHwnd(targetWindow, TRUE, &dcompTarget)) ||
			FAILED(dcompDevice->CreateVisual(&dcompVisual)) ||
			FAILED(dcompVisual->SetContent(swapChain)) ||
			FAILED(dcompTarget->SetRoot(dcompVisual)) ||
			FAILED(dcompDevice->Commit()))
			return false;

		ComPtr<ID3D11Texture2D> frameBuffer;
		if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(frameBuffer.GetAddressOf()))))
			return false;

		return SUCCEEDED(device->CreateRenderTargetView(frameBuffer.Get(), nullptr, &renderTarget));
	}

	void Dx11Renderer::ClearTransparent() {
		const float transparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		context->OMSetRenderTargets(1, &renderTarget, nullptr);
		context->ClearRenderTargetView(renderTarget, transparent);
	}

	void Dx11Renderer::Present() {
		swapChain->Present(1, 0);
	}

	void Dx11Renderer::Shutdown() {
		if (dcompVisual) {
			dcompVisual->Release();
			dcompVisual = nullptr;
		}
		if (dcompTarget) {
			dcompTarget->Release();
			dcompTarget = nullptr;
		}
		if (dcompDevice) {
			dcompDevice->Release();
			dcompDevice = nullptr;
		}
		if (renderTarget) {
			renderTarget->Release();
			renderTarget = nullptr;
		}
		if (swapChain) {
			swapChain->Release();
			swapChain = nullptr;
		}
		if (context) {
			context->Release();
			context = nullptr;
		}
		if (device) {
			device->Release();
			device = nullptr;
		}
	}
}
