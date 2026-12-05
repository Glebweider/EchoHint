#include "platform/Win32OverlayWindow.h"
#include "core/Log.h"

#include <shellapi.h>
#include <cmath>
#include "imgui.h"
#include "imgui_internal.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message, WPARAM key, LPARAM data);

namespace Platform {
	using ImGui::GetMainViewport;
	using std::vector;

	namespace {
		constexpr UINT kWmTrayIcon = WM_USER + 101;
		constexpr UINT kIdTrayToggle = 2001;
		constexpr UINT kIdTrayExit = 2002;
		constexpr int kToggleMainHotkeyId = 1;

		Win32OverlayWindow* gActiveOverlay = nullptr;

		HWND CreateFullscreenLayeredWindow(HINSTANCE instance, const wchar_t* className, WNDPROC proc, HWND owner) {
			WNDCLASSW wc{};
			wc.lpfnWndProc = proc;
			if (owner)
				wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));

			wc.hInstance = instance;
			wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
			wc.lpszClassName = className;

			RECT desktop{};
			if ((!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) || !SystemParametersInfoW(
				SPI_GETWORKAREA, 0, &desktop, 0))
				return nullptr;

			const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
			const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
			const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
			const int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);

			const DWORD exStyle = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW | (owner
					? 0
					: (WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP));

			return CreateWindowExW(
				exStyle, className, L"EchoHint", WS_POPUP,
				left, top, width, height,
				owner, nullptr, instance, nullptr
			);
		}
	}

	bool Win32OverlayWindow::CreateVisualWindow(HINSTANCE instance) {
		gActiveOverlay = this;
		visualWindow_ = CreateFullscreenLayeredWindow(instance, L"EchoHintOverlay", DefWindowProcW, nullptr);
		return visualWindow_ != nullptr;
	}

	bool Win32OverlayWindow::CreateInputWindow(HINSTANCE instance) {
		inputWindow_ = CreateFullscreenLayeredWindow(instance, L"EchoHintInput", WindowProc, visualWindow_);
		if (!inputWindow_ || !SetLayeredWindowAttributes(inputWindow_, 0, 1, LWA_ALPHA))
			return false;

		// До первого кадра делаем окно полностью прозрачным для кликов.
		HRGN emptyRegion = CreateRectRgn(0, 0, 0, 0);
		if (!SetWindowRgn(inputWindow_, emptyRegion, TRUE))
			DeleteObject(emptyRegion);

		AddTrayIcon();
		return true;
	}

	void Win32OverlayWindow::Destroy() {
		RemoveTrayIcon();
		SetMenuClickWatch(false);

		if (visualWindow_) {
			DestroyWindow(visualWindow_);
			visualWindow_ = nullptr;
		}

		inputWindow_ = nullptr;
		gActiveOverlay = nullptr;
	}

	bool Win32OverlayWindow::RegisterToggleHotkey() {
		hotkeyReady_ = RegisterHotKey(inputWindow_, kToggleMainHotkeyId, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F8) !=
			FALSE;
		return hotkeyReady_;
	}

	bool Win32OverlayWindow::PollEvents(bool& toggleRequested) {
		toggleRequested = false;
		MSG message{};

		while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
			if (message.message == WM_QUIT)
				return false;

			if (message.message == WM_HOTKEY && message.wParam == kToggleMainHotkeyId) {
				toggleRequested = true;
				continue;
			}

			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
		return true;
	}

	void Win32OverlayWindow::UpdateInputRegion(const vector<ImRect>& clickableRects) {
		HRGN combined = CreateRectRgn(0, 0, 0, 0);
		HRGN temp = CreateRectRgn(0, 0, 0, 0);

		if (!combined || !temp) {
			if (combined)
				DeleteObject(combined);
			if (temp)
				DeleteObject(temp);
			return;
		}

		const ImVec2 origin = GetMainViewport()->Pos;
		for (const ImRect& rect : clickableRects) {
			SetRectRgn(
				temp,
				static_cast<int>(floor(rect.Min.x - origin.x)),
				static_cast<int>(floor(rect.Min.y - origin.y)),
				static_cast<int>(ceil(rect.Max.x - origin.x)),
				static_cast<int>(ceil(rect.Max.y - origin.y))
			);
			CombineRgn(combined, combined, temp, RGN_OR);
		}

		const bool unchanged = (GetWindowRgn(inputWindow_, temp) != ERROR) && EqualRgn(combined, temp);
		DeleteObject(temp);

		if (unchanged || !SetWindowRgn(inputWindow_, combined, TRUE))
			DeleteObject(combined);
	}

	void Win32OverlayWindow::SetMenuClickWatch(bool enabled) {
		if (watchingMenuClicks_ == enabled || !inputWindow_)
			return;

		RAWINPUTDEVICE mouse{};
		mouse.usUsagePage = 1;
		mouse.usUsage = 2;
		mouse.dwFlags = enabled ? RIDEV_INPUTSINK : RIDEV_REMOVE;
		mouse.hwndTarget = enabled ? inputWindow_ : nullptr;

		if (RegisterRawInputDevices(&mouse, 1, sizeof(mouse)))
			watchingMenuClicks_ = enabled;
	}

	bool Win32OverlayWindow::ConsumeOutsideClickFlag() {
		const bool triggered = dismissMenus_;
		dismissMenus_ = false;
		return triggered;
	}

	void Win32OverlayWindow::SetOpacity(float opacity) {
		const BYTE alpha = static_cast<BYTE>(opacity * 255.0f + 0.5f);
		SetLayeredWindowAttributes(visualWindow_, 0, alpha, LWA_ALPHA);
	}

	void Win32OverlayWindow::SetCaptureProtection(bool excludeFromCapture) {
		if (captureProtectedInitialized_ && excludeFromCapture == lastHideFromCapture_)
			return;

		const DWORD affinity = excludeFromCapture ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE;
		if (SetWindowDisplayAffinity(visualWindow_, affinity)) {
			lastHideFromCapture_ = excludeFromCapture;
			captureProtectedInitialized_ = true;
		}
	}

	void Win32OverlayWindow::ShowOverlay() {
		ShowWindow(visualWindow_, SW_SHOWNOACTIVATE);
	}

	void Win32OverlayWindow::EnsureInputVisible() {
		if (!IsWindowVisible(inputWindow_))
			ShowWindow(inputWindow_, SW_SHOWNOACTIVATE);
	}

	void Win32OverlayWindow::AddTrayIcon() {
		NOTIFYICONDATAW nid{};
		nid.cbSize = sizeof(nid);
		nid.hWnd = inputWindow_;
		nid.uID = 1;
		nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
		nid.uCallbackMessage = kWmTrayIcon;
		nid.hIcon = LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION));
		wcscpy_s(nid.szTip, L"EchoHint");
		Shell_NotifyIconW(NIM_ADD, &nid);
	}

	void Win32OverlayWindow::RemoveTrayIcon() {
		if (!inputWindow_)
			return;

		NOTIFYICONDATAW nid{};
		nid.cbSize = sizeof(nid);
		nid.hWnd = inputWindow_;
		nid.uID = 1;
		Shell_NotifyIconW(NIM_DELETE, &nid);
	}

	void Win32OverlayWindow::HandleOutsideMouseRawInput(HRAWINPUT rawHandle) {
		if (!watchingMenuClicks_ || !IsWindowEnabled(inputWindow_) || GetCapture() == inputWindow_)
			return;

		RAWINPUT input{};
		UINT size = sizeof(input);
		if (GetRawInputData(rawHandle, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) != size || input.header.dwType
			!= RIM_TYPEMOUSE)
			return;

		constexpr USHORT kMouseClick = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN |
			RI_MOUSE_MIDDLE_BUTTON_DOWN;
		if (!(input.data.mouse.usButtonFlags & kMouseClick))
			return;

		const DWORD pos = GetMessagePos();
		const POINT point{static_cast<short>(LOWORD(pos)), static_cast<short>(HIWORD(pos))};
		if (WindowFromPoint(point) != inputWindow_)
			dismissMenus_ = true;
	}

	LRESULT CALLBACK Win32OverlayWindow::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
		if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam))
			return 1;

		switch (message) {
			case WM_INPUT: if (gActiveOverlay)
					gActiveOverlay->HandleOutsideMouseRawInput(reinterpret_cast<HRAWINPUT>(lParam));
				break;

			case WM_ACTIVATEAPP: if (!wParam && gActiveOverlay && gActiveOverlay->watchingMenuClicks_ &&
					IsWindowEnabled(window))
					gActiveOverlay->dismissMenus_ = true;
				break;

			case kWmTrayIcon: if (lParam == WM_LBUTTONUP) {
					PostMessageW(window, WM_HOTKEY, kToggleMainHotkeyId, 0);
				} else if (lParam == WM_RBUTTONUP) {
					POINT pt{};
					GetCursorPos(&pt);
					HMENU menu = CreatePopupMenu();

					AppendMenuW(menu, MF_STRING, kIdTrayToggle, L"Показать / Скрыть оверлей");
					AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
					AppendMenuW(menu, MF_STRING, kIdTrayExit, L"Выход");

					SetForegroundWindow(window);
					const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, window, nullptr);
					DestroyMenu(menu);

					if (cmd == kIdTrayToggle)
						PostMessageW(window, WM_HOTKEY, kToggleMainHotkeyId, 0);
					if (cmd == kIdTrayExit)
						PostMessageW(window, WM_CLOSE, 0, 0);
				}
				return 0;

			case WM_KEYDOWN: if (wParam == VK_ESCAPE) {
					PostMessageW(window, WM_CLOSE, 0, 0);
					return 0;
				}
				break;

			case WM_DESTROY: PostQuitMessage(0);
				return 0;
		}

		return DefWindowProcW(window, message, wParam, lParam);
	}
}
