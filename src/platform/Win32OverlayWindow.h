#pragma once

#include <windows.h>
#include <vector>

struct ImRect;

namespace Platform {
	// Управляет двумя окнами Windows:
	// 1. visualWindow — прозрачное окно на весь виртуальный экран, куда рисуется DirectX 11 / ImGui.
	// 2. inputWindow — невидимое окно-перехватчик, у которого задаётся точный регион кликабельных панелей
	//    (всё остальное пропускает клики мыши в приложения под оверлеем).
	class Win32OverlayWindow {
	public:
		bool CreateVisualWindow(HINSTANCE instance);
		bool CreateInputWindow(HINSTANCE instance);
		void Destroy();

		HWND VisualHandle() const { return visualWindow_; }
		HWND InputHandle() const { return inputWindow_; }

		// Регистрирует глобальную клавишу Ctrl+Alt+F8 для показа/скрытия главной панели.
		bool RegisterToggleHotkey();
		bool IsHotkeyReady() const { return hotkeyReady_; }

		// Обрабатывает очередь сообщений Windows. Возвращает false, если приложение нужно закрыть.
		// toggleRequested становится true, если пользователь нажал Ctrl+Alt+F8 или кликнул по иконке в трее.
		bool PollEvents(bool& toggleRequested);

		// Обновляет список прямоугольников, которые перехватывают клики мыши (остальной экран — click-through).
		void UpdateInputRegion(const std::vector<ImRect>& clickableRects);

		// Включает/выключает отслеживание кликов вне окна (чтобы закрывать открытые меню).
		void SetMenuClickWatch(bool enabled);

		// Возвращает true, если пользователь кликнул мимо открытых поповеров/меню.
		bool ConsumeOutsideClickFlag();

		// Меняет общую прозрачность оверлея и защиту от попадания в запись экрана/стрим.
		void SetOpacity(float opacity);
		void SetCaptureProtection(bool excludeFromCapture);

		void ShowOverlay();
		void EnsureInputVisible();

	private:
		static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
		void HandleOutsideMouseRawInput(HRAWINPUT rawHandle);
		void AddTrayIcon();
		void RemoveTrayIcon();

		HWND visualWindow_ = nullptr;
		HWND inputWindow_ = nullptr;
		bool hotkeyReady_ = false;
		bool watchingMenuClicks_ = false;
		bool dismissMenus_ = false;
		bool captureProtectedInitialized_ = false;
		bool lastHideFromCapture_ = false;
	};
}
