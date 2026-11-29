#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <filesystem>
#include <cmath>
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "gdi32.lib")
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "ui/OverlayUI.h"

using namespace ImGui;
using namespace std;


// Эта функция уже написана в imgui_impl_win32.cpp.
// Объявление нужно, чтобы передавать ей сообщения Windows о мыши и клавиатуре.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message, WPARAM key, LPARAM data);

// Объекты, которые DirectX создаёт для рисования.
struct Graphics {
	ID3D11Device* device = nullptr;
	ID3D11DeviceContext* context = nullptr;
	IDXGISwapChain1* swapChain = nullptr;
	ID3D11RenderTargetView* renderTarget = nullptr;
	IDCompositionDevice* dcompDevice = nullptr;
	IDCompositionTarget* dcompTarget = nullptr;
	IDCompositionVisual* dcompVisual = nullptr;
};

static LRESULT CALLBACK HandleWindowMessage(HWND window, UINT message, WPARAM key, LPARAM data) {
	// Сначала даём ImGui обработать движение мыши, нажатия и перетаскивание.
	if (ImGui_ImplWin32_WndProcHandler(window, message, key, data))
		return 1;

	switch (message) {
		case WM_KEYDOWN:
			if (key == VK_ESCAPE) {
				PostMessageW(window, WM_CLOSE, 0, 0);
				return 0;
			}
			break;

		case WM_DESTROY: PostQuitMessage(0);
			return 0;
	}

	return DefWindowProcW(window, message, key, data);
}

static HWND CreateOverlayWindow(HINSTANCE application) {
	const wchar_t* className = L"EchoHintOverlay";

	WNDCLASSW windowClass{};
	windowClass.lpfnWndProc = HandleWindowMessage;
	windowClass.hInstance = application;
	windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // Стрелка
	windowClass.lpszClassName = className;

	RECT desktop{};
	if (!RegisterClassW(&windowClass) || !SystemParametersInfoW(SPI_GETWORKAREA, 0, &desktop, 0))
		return nullptr;


	const int desktopLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
	const int desktopTop = GetSystemMetrics(SM_YVIRTUALSCREEN);

	// Общая ширина и высота области, охватывающей все мониторы.
	const int desktopWidth = GetSystemMetrics(SM_CXVIRTUALSCREEN);
	const int desktopHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);
	HWND window = CreateWindowExW(
		WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW,
		className,
		L"EchoHint",
		WS_POPUP,
		desktopLeft,
		desktopTop,
		desktopWidth,
		desktopHeight,
		nullptr,
		nullptr,
		application,
		nullptr
	);
	return window;
}

static bool CreateGraphics(HWND window, Graphics& graphics) {
	HRESULT hr = D3D11CreateDevice(
		nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
		D3D11_SDK_VERSION, &graphics.device, nullptr, &graphics.context
	);
	if (FAILED(hr))
		return false;

	IDXGIDevice* dxgiDevice = nullptr;
	IDXGIAdapter* adapter = nullptr;
	IDXGIFactory2* factory = nullptr;

	graphics.device->QueryInterface(IID_PPV_ARGS(&dxgiDevice));
	dxgiDevice->GetAdapter(&adapter);
	adapter->GetParent(IID_PPV_ARGS(&factory));

	RECT rc{};
	GetClientRect(window, &rc);

	DXGI_SWAP_CHAIN_DESC1 scd{};
	scd.Width = rc.right - rc.left;
	scd.Height = rc.bottom - rc.top;
	scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	scd.BufferCount = 2;
	scd.SampleDesc.Count = 1;
	scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
	scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

	hr = factory->CreateSwapChainForComposition(graphics.device, &scd, nullptr, &graphics.swapChain);
	factory->Release();
	adapter->Release();
	if (FAILED(hr)) {
		dxgiDevice->Release();
		return false;
	}

	DCompositionCreateDevice(dxgiDevice, IID_PPV_ARGS(&graphics.dcompDevice));
	dxgiDevice->Release();

	graphics.dcompDevice->CreateTargetForHwnd(window, TRUE, &graphics.dcompTarget);
	graphics.dcompDevice->CreateVisual(&graphics.dcompVisual);
	graphics.dcompVisual->SetContent(graphics.swapChain);
	graphics.dcompTarget->SetRoot(graphics.dcompVisual);
	graphics.dcompDevice->Commit();

	ID3D11Texture2D* frameBuffer = nullptr;
	graphics.swapChain->GetBuffer(0, IID_PPV_ARGS(&frameBuffer));
	hr = graphics.device->CreateRenderTargetView(frameBuffer, nullptr, &graphics.renderTarget);
	frameBuffer->Release();

	return SUCCEEDED(hr);
}

static void ReleaseGraphics(Graphics& graphics) {
	if (graphics.dcompVisual) graphics.dcompVisual->Release();
	if (graphics.dcompTarget) graphics.dcompTarget->Release();
	if (graphics.dcompDevice) graphics.dcompDevice->Release();
	if (graphics.renderTarget) graphics.renderTarget->Release();
	if (graphics.swapChain) graphics.swapChain->Release();
	if (graphics.context) graphics.context->Release();
	if (graphics.device) graphics.device->Release();
}

static void LoadInterfaceFont() {
	wchar_t windowsDirectory[MAX_PATH]{};
	GetWindowsDirectoryW(windowsDirectory, MAX_PATH);

	auto fontsDirectory = filesystem::path(windowsDirectory) / L"Fonts";
	auto fontPath = fontsDirectory / L"segoeuib.ttf";
	auto iconFontPath = fontsDirectory / L"seguisym.ttf";

	ImGuiIO& input = GetIO();
	input.Fonts->AddFontFromFileTTF(
		fontPath.string().c_str(),
		18.0f,
		nullptr,
		input.Fonts->GetGlyphRangesCyrillic()
	);

	static const ImWchar iconRange[] = {0x283F, 0x283F, 0};
	ImFontConfig config{};
	config.MergeMode = true;

	input.Fonts->AddFontFromFileTTF(
		iconFontPath.string().c_str(),
		18.0f,
		&config,
		iconRange
	);
}

static void UpdateOverlayRegion(HWND window) {
	HRGN region = CreateRectRgn(0, 0, 0, 0);
	HRGN panelRegion = CreateRectRgn(0, 0, 0, 0);

	if (!region || !panelRegion) {
		if (region) DeleteObject(region);
		if (panelRegion) DeleteObject(panelRegion);
		return;
	}

	const ImVec2 origin = GetMainViewport()->Pos;

	for (ImGuiWindow* panel : GetCurrentContext()->Windows) {
		if (!panel->Active || panel->Hidden || (panel->Flags & ImGuiWindowFlags_NoMouseInputs))
			continue;

		const ImRect& rect = panel->OuterRectClipped;
		if (rect.Min.x >= rect.Max.x || rect.Min.y >= rect.Max.y)
			continue;

		SetRectRgn(
			panelRegion,
			static_cast<int>(floor(rect.Min.x - origin.x)),
			static_cast<int>(floor(rect.Min.y - origin.y)),
			static_cast<int>(ceil(rect.Max.x - origin.x)),
			static_cast<int>(ceil(rect.Max.y - origin.y))
		);
		CombineRgn(region, region, panelRegion, RGN_OR);
	}

	const bool sameRegion = GetWindowRgn(window, panelRegion) != ERROR
		&& EqualRgn(region, panelRegion);

	DeleteObject(panelRegion);

	// После успешного SetWindowRgn памятью region управляет Windows.
	if (sameRegion || !SetWindowRgn(window, region, TRUE))
		DeleteObject(region);
}

// точка входа приложения WinMain
int WINAPI WinMain(HINSTANCE application, HINSTANCE, LPSTR, int) {
	ImGui_ImplWin32_EnableDpiAwareness();

	HWND window = CreateOverlayWindow(application);
	if (!window) {
		MessageBoxW(nullptr, L"Не удалось создать оверлей.", L"EchoHint", MB_ICONERROR);
		return 1;
	}

	Graphics graphics;
	if (!CreateGraphics(window, graphics)) {
		MessageBoxW(nullptr, L"Не удалось запустить DirectX 11.", L"EchoHint", MB_ICONERROR);
		ReleaseGraphics(graphics);
		DestroyWindow(window);
		return 1;
	}

	IMGUI_CHECKVERSION();
	CreateContext();

	// TODO: Оптимизировать получение
	ImGuiIO GIO = GetIO();
	GIO.IniFilename = nullptr;
	GIO.ConfigWindowsMoveFromTitleBarOnly = true;
	GIO.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

	LoadInterfaceFont();
	SetupOverlayStyle();

	ImGui_ImplWin32_Init(window);
	ImGui_ImplDX11_Init(graphics.device, graphics.context);

	ShowWindow(window, SW_SHOWNOACTIVATE);

	UiState state;
	bool running = true;

	while (running) {
		// Забираем события, накопившиеся с предыдущего кадра.
		MSG message{};
		while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
			if (message.message == WM_QUIT) {
				running = false;
				break;
			}

			TranslateMessage(&message);
			DispatchMessageW(&message);
		}

		if (!running)
			break;

		// Начинаем кадр и описываем панели.
		ImGui_ImplDX11_NewFrame();
		ImGui_ImplWin32_NewFrame();
		NewFrame();

		DrawOverlayUI(state);

		// Очищаем слой цветом прозрачности и рисуем поверх него панели.
		Render();
		UpdateOverlayRegion(window);

		const float transparentBackground[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		graphics.context->OMSetRenderTargets(1, &graphics.renderTarget, nullptr);
		graphics.context->ClearRenderTargetView(graphics.renderTarget, transparentBackground);

		ImGui_ImplDX11_RenderDrawData(GetDrawData());
		graphics.swapChain->Present(1, 0);
	}

	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();

	DestroyContext();
	ReleaseGraphics(graphics);

	return 0;
}
