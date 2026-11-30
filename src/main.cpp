#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <filesystem>
#include <cmath>
#include <algorithm>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "core/Settings.h"
#include "ui/OverlayUI.h"
#include "ui/Widgets.h"
#include "ui/panels/ScreenCapture.h"
#include "ui/panels/WidgetPanel.h"

#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")


using namespace ImGui;
using namespace std;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message, WPARAM key, LPARAM data);
constexpr UINT WM_TRAYICON = WM_USER + 101;
constexpr UINT ID_TRAY_TOGGLE = 2001;
constexpr UINT ID_TRAY_EXIT = 2002;
constexpr int kToggleMainHotkey = 1;


struct Graphics {
	ID3D11Device* device = nullptr;
	ID3D11DeviceContext* context = nullptr;
	IDXGISwapChain1* swapChain = nullptr;
	ID3D11RenderTargetView* renderTarget = nullptr;
	IDCompositionDevice* dcompDevice = nullptr;
	IDCompositionTarget* dcompTarget = nullptr;
	IDCompositionVisual* dcompVisual = nullptr;
};


namespace {
	bool dismissMenus = false;
	bool watchingMenuClicks = false;

	void WatchMenuClicks(HWND window, bool enabled) {
		if (watchingMenuClicks == enabled)
			return;

		RAWINPUTDEVICE mouse{};
		mouse.usUsagePage = 1;
		mouse.usUsage = 2;
		mouse.dwFlags = enabled ? RIDEV_INPUTSINK : RIDEV_REMOVE;
		mouse.hwndTarget = enabled ? window : nullptr;

		if (RegisterRawInputDevices(&mouse, 1, sizeof(mouse)))
			watchingMenuClicks = enabled;
	}

	void CheckOutsideClick(HWND window, HRAWINPUT handle) {
		if (!watchingMenuClicks || !IsWindowEnabled(window) || GetCapture() == window)
			return;

		RAWINPUT input{};
		UINT size = sizeof(input);
		if (GetRawInputData(handle, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) != size ||
			input.header.dwType != RIM_TYPEMOUSE)
			return;

		constexpr USHORT kClick = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_MIDDLE_BUTTON_DOWN;
		if (!(input.data.mouse.usButtonFlags & kClick))
			return;

		const DWORD position = GetMessagePos();
		const POINT point = {static_cast<short>(LOWORD(position)), static_cast<short>(HIWORD(position))};
		if (WindowFromPoint(point) != window)
			dismissMenus = true;
	}

	void AddTrayIcon(HWND hwnd) {
		NOTIFYICONDATAW nid{};
		nid.cbSize = sizeof(nid);
		nid.hWnd = hwnd;
		nid.uID = 1;
		nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
		nid.uCallbackMessage = WM_TRAYICON;
		nid.hIcon = LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION));
		wcscpy_s(nid.szTip, L"EchoHint");
		Shell_NotifyIconW(NIM_ADD, &nid);
	}

	void RemoveTrayIcon(HWND hwnd) {
		NOTIFYICONDATAW nid{};
		nid.cbSize = sizeof(nid);
		nid.hWnd = hwnd;
		nid.uID = 1;
		Shell_NotifyIconW(NIM_DELETE, &nid);
	}
}

static LRESULT CALLBACK HandleWindowMessage(HWND window, UINT message, WPARAM key, LPARAM data) {
	if (ImGui_ImplWin32_WndProcHandler(window, message, key, data))
		return 1;

	switch (message) {
		case WM_INPUT: CheckOutsideClick(window, reinterpret_cast<HRAWINPUT>(data));
			break;

		case WM_ACTIVATEAPP: if (!key && watchingMenuClicks && IsWindowEnabled(window))
				dismissMenus = true;
			break;

		case WM_TRAYICON: if (data == WM_LBUTTONUP) {
				PostMessageW(window, WM_HOTKEY, kToggleMainHotkey, 0);
			} else if (data == WM_RBUTTONUP) {
				POINT pt{};
				GetCursorPos(&pt);
				HMENU menu = CreatePopupMenu();
				AppendMenuW(menu, MF_STRING, ID_TRAY_TOGGLE, L"Показать / Скрыть оверлей");
				AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
				AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"Выход");
				SetForegroundWindow(window);
				UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, window, nullptr);
				DestroyMenu(menu);
				if (cmd == ID_TRAY_TOGGLE) PostMessageW(window, WM_HOTKEY, kToggleMainHotkey, 0);
				if (cmd == ID_TRAY_EXIT) PostMessageW(window, WM_CLOSE, 0, 0);
			}
			return 0;

		case WM_KEYDOWN: if (key == VK_ESCAPE) {
				PostMessageW(window, WM_CLOSE, 0, 0);
				return 0;
			}
			break;

		case WM_DESTROY: PostQuitMessage(0);
			return 0;
	}

	return DefWindowProcW(window, message, key, data);
}

static HWND CreateOverlayWindow(HINSTANCE application, HWND owner = nullptr) {
	const wchar_t* className = owner ? L"EchoHintInput" : L"EchoHintOverlay";

	WNDCLASSW windowClass{};
	windowClass.lpfnWndProc = owner ? HandleWindowMessage : DefWindowProcW;
	if (owner) windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
	windowClass.hInstance = application;
	windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
	windowClass.lpszClassName = className;

	RECT desktop{};
	if ((!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) ||
		!SystemParametersInfoW(SPI_GETWORKAREA, 0, &desktop, 0))
		return nullptr;

	const int desktopLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
	const int desktopTop = GetSystemMetrics(SM_YVIRTUALSCREEN);
	const int desktopWidth = GetSystemMetrics(SM_CXVIRTUALSCREEN);
	const int desktopHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);

	return CreateWindowExW(
		WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW |
		(owner ? 0 : WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP),
		className,
		L"EchoHint",
		WS_POPUP,
		desktopLeft,
		desktopTop,
		desktopWidth,
		desktopHeight,
		owner,
		nullptr,
		application,
		nullptr
	);
}

static bool CreateGraphics(HWND window, Graphics& graphics) {
	HRESULT hr = D3D11CreateDevice(
		nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
		D3D11_SDK_VERSION, &graphics.device, nullptr, &graphics.context
	);
	if (FAILED(hr))
		return false;

	using Microsoft::WRL::ComPtr;
	ComPtr<IDXGIDevice> dxgiDevice;
	ComPtr<IDXGIAdapter> adapter;
	ComPtr<IDXGIFactory2> factory;

	if (FAILED(graphics.device->QueryInterface(IID_PPV_ARGS(dxgiDevice.GetAddressOf()))) ||
		FAILED(dxgiDevice->GetAdapter(adapter.GetAddressOf())) ||
		FAILED(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf()))))
		return false;

	RECT rc{};
	if (!GetClientRect(window, &rc))
		return false;

	DXGI_SWAP_CHAIN_DESC1 scd{};
	scd.Width = rc.right - rc.left;
	scd.Height = rc.bottom - rc.top;
	scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	scd.BufferCount = 2;
	scd.SampleDesc.Count = 1;
	scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
	scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

	if (FAILED(factory->CreateSwapChainForComposition(graphics.device, &scd, nullptr, &graphics.swapChain)))
		return false;

	if (FAILED(DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&graphics.dcompDevice))) ||
		FAILED(graphics.dcompDevice->CreateTargetForHwnd(window, TRUE, &graphics.dcompTarget)) ||
		FAILED(graphics.dcompDevice->CreateVisual(&graphics.dcompVisual)) ||
		FAILED(graphics.dcompVisual->SetContent(graphics.swapChain)) ||
		FAILED(graphics.dcompTarget->SetRoot(graphics.dcompVisual)) ||
		FAILED(graphics.dcompDevice->Commit()))
		return false;

	ComPtr<ID3D11Texture2D> frameBuffer;
	if (FAILED(graphics.swapChain->GetBuffer(0, IID_PPV_ARGS(frameBuffer.GetAddressOf()))))
		return false;

	return SUCCEEDED(graphics.device->CreateRenderTargetView(frameBuffer.Get(), nullptr, &graphics.renderTarget));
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
	WidgetPanel::LoadFonts(fontsDirectory);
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

	for (const ImRect& rect : OverlayInputRects()) {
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

	if (sameRegion || !SetWindowRgn(window, region, TRUE))
		DeleteObject(region);
}

static void SetOverlayOpacity(HWND visual, const UiState& state) {
	const float opacity = state.showMain ? 1.0f : clamp(state.opacity, 0.35f, 1.0f);
	SetLayeredWindowAttributes(visual, 0, static_cast<BYTE>(opacity * 255.0f + 0.5f), LWA_ALPHA);
}

static void ApplyCaptureProtection(HWND visualWindow, bool hideApp) {
	static bool initialized = false;
	static bool lastHideApp = false;
	if (initialized && hideApp == lastHideApp)
		return;

	const DWORD affinity = hideApp ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE;
	if (SetWindowDisplayAffinity(visualWindow, affinity)) {
		lastHideApp = hideApp;
		initialized = true;
	}
}

int WINAPI WinMain(HINSTANCE application, HINSTANCE, LPSTR, int) {
	ImGui_ImplWin32_EnableDpiAwareness();
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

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

	SetCaptureDevice(graphics.device);

	IMGUI_CHECKVERSION();
	CreateContext();

	ImGuiIO& GIO = GetIO();
	GIO.IniFilename = nullptr;
	GIO.ConfigWindowsMoveFromTitleBarOnly = true;
	GIO.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

	LoadInterfaceFont();
	SetupOverlayStyle();

	HWND inputWindow = CreateOverlayWindow(application, window);
	if (!inputWindow || !SetLayeredWindowAttributes(inputWindow, 0, 1, LWA_ALPHA)) {
		MessageBoxW(window, L"Не удалось создать окно ввода.", L"EchoHint", MB_ICONERROR);
		ReleaseGraphics(graphics);
		DestroyWindow(window);
		return 1;
	}

	// Сразу обнуляем регион ввода, чтобы до первого кадра клики проходили сквозь фон
	HRGN emptyRgn = CreateRectRgn(0, 0, 0, 0);
	if (!SetWindowRgn(inputWindow, emptyRgn, TRUE))
		DeleteObject(emptyRgn);

	AddTrayIcon(inputWindow);

	ImGui_ImplWin32_Init(inputWindow);
	ImGui_ImplDX11_Init(graphics.device, graphics.context);

	ShowWindow(window, SW_SHOWNOACTIVATE);

	UiState state;
	LoadSettings(state);
	bool running = true;

	const bool hotkeyReady = RegisterHotKey(inputWindow, kToggleMainHotkey, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT,
											VK_F8);

	if (!hotkeyReady) {
		MessageBoxW(window, L"Не удалось зарегистрировать Ctrl + Alt + F8.",
					L"EchoHint", MB_ICONWARNING);
		state.showMain = true;
	}

	bool previousShowMain = state.showMain;
	float previousOpacity = state.opacity;
	SetOverlayOpacity(window, state);
	ApplyCaptureProtection(window, state.hideApp);

	while (running) {
		MSG message{};
		while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
			if (message.message == WM_QUIT) {
				running = false;
				break;
			}
			if (message.message == WM_HOTKEY && message.wParam == kToggleMainHotkey) {
				state.showMain = !state.showMain;
				MarkSettingsChanged();
				continue;
			}
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}

		if (!running)
			break;

		ImGui_ImplDX11_NewFrame();
		ImGui_ImplWin32_NewFrame();
		NewFrame();

		if (dismissMenus || !state.showMain) {
			ClosePopupsOverWindow(nullptr, false);
			dismissMenus = false;
		}

		OverlayInputRects().clear();
		DrawOverlayUI(state);
		UpdateSettings(state);
		ApplyCaptureProtection(window, state.hideApp);

		if (!hotkeyReady)
			state.showMain = true;

		if (state.showMain != previousShowMain || state.opacity != previousOpacity) {
			SetOverlayOpacity(window, state);
			previousShowMain = state.showMain;
			previousOpacity = state.opacity;
		}

		Render();
		UpdateOverlayRegion(inputWindow);
		WatchMenuClicks(inputWindow, !GetCurrentContext()->OpenPopupStack.empty());
		if (!IsWindowVisible(inputWindow)) ShowWindow(inputWindow, SW_SHOWNOACTIVATE);

		const float transparentBackground[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		graphics.context->OMSetRenderTargets(1, &graphics.renderTarget, nullptr);
		graphics.context->ClearRenderTargetView(graphics.renderTarget, transparentBackground);

		ImGui_ImplDX11_RenderDrawData(GetDrawData());
		graphics.swapChain->Present(1, 0);

		erase_if(state.pendingImages, [](AttachedImage& image) {
			if (!image.removeAfterRender)
				return false;

			ReleaseAttachedImage(image);
			return true;
		});
	}

	RemoveTrayIcon(inputWindow);
	WatchMenuClicks(inputWindow, false);
	FlushSettings(state);
	for (AttachedImage& img : state.pendingImages) {
		ReleaseAttachedImage(img);
	}

	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();

	DestroyContext();
	ReleaseGraphics(graphics);

	return 0;
}
