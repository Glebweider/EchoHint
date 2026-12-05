#include "core/Log.h"
#include "core/AudioCapture.h"
#include "core/Transcriber.h"
#include "core/Settings.h"
#include "platform/Dx11Renderer.h"
#include "platform/Win32OverlayWindow.h"
#include "ui/OverlayUI.h"
#include "ui/Widgets.h"
#include "ui/panels/AnswersPanel.h"
#include "ui/panels/ScreenCapture.h"
#include "ui/panels/WidgetPanel.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <filesystem>
#include <windows.h>

#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")

namespace {
	using namespace Platform;
	using namespace ImGui;
	using WidgetPanel::LoadFonts;
	using std::clamp;

	// Загружает системные шрифты Windows
	void LoadInterfaceFonts() {
		wchar_t windowsDir[MAX_PATH]{};
		GetWindowsDirectoryW(windowsDir, MAX_PATH);

		const path fontsDir = path(windowsDir) / L"Fonts";
		const path mainFontPath = fontsDir / L"segoeuib.ttf";
		const path iconFontPath = fontsDir / L"seguisym.ttf";

		ImGuiIO& io = GetIO();
		io.Fonts->AddFontFromFileTTF(
			mainFontPath.string().c_str(),
			18.0f,
			nullptr,
			io.Fonts->GetGlyphRangesCyrillic()
		);

		static const ImWchar kDragIconRange[] = {0x283F, 0x283F, 0};
		ImFontConfig iconConfig{};
		iconConfig.MergeMode = true;

		io.Fonts->AddFontFromFileTTF(
			iconFontPath.string().c_str(),
			18.0f,
			&iconConfig,
			kDragIconRange
		);

		LoadFonts(fontsDir);
	}

	void ApplyOverlayOpacity(Win32OverlayWindow& overlay, const UiState& state) {
		const float targetOpacity = state.showMain ? 1.0f : clamp(state.opacity, 0.35f, 1.0f);
		overlay.SetOpacity(targetOpacity);
	}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
	LogInfo("Main", "Инициализация приложения и подготовка к старту.");
	ImGui_ImplWin32_EnableDpiAwareness();
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	// Создаём прозрачное окно оверлея и запускаем DirectX 11.
	Win32OverlayWindow overlay;
	if (!overlay.CreateVisualWindow(instance)) {
		LogError("Main", "Не удалось создать оверлей");
		MessageBoxW(nullptr, L"Не удалось создать оверлей.", L"EchoHint", MB_ICONERROR);
		return 1;
	}

	Dx11Renderer renderer;
	if (!renderer.Initialize(overlay.VisualHandle())) {
		LogError("Main", "Не удалось запустить DirectX 11");
		MessageBoxW(nullptr, L"Не удалось запустить DirectX 11.", L"EchoHint", MB_ICONERROR);

		renderer.Shutdown();
		overlay.Destroy();
		return 1;
	}

	LogInfo("Main", "DirectX и вся графика готова к рендеру");
	SetCaptureDevice(renderer.device);

	// Инициализируем Dear ImGui.
	IMGUI_CHECKVERSION();
	CreateContext();

	ImGuiIO& io = GetIO();
	io.IniFilename = nullptr;
	io.ConfigWindowsMoveFromTitleBarOnly = true;
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

	LoadInterfaceFonts();
	SetupOverlayStyle();

	if (!overlay.CreateInputWindow(instance)) {
		LogError("Main", "Не удалось создать окно ввода");
		MessageBoxW(overlay.VisualHandle(), L"Не удалось создать окно ввода.", L"EchoHint", MB_ICONERROR);
		
		DestroyContext();
		renderer.Shutdown();
		overlay.Destroy();
		return 1;
	}

	ImGui_ImplWin32_Init(overlay.InputHandle());
	ImGui_ImplDX11_Init(renderer.device, renderer.context);
	overlay.ShowOverlay();

	// Загружаем настройки и регистрируем глобальный хоткей Ctrl+Alt+F8.
	UiState state;
	LoadSettings(state);
	Transcriber::SetSpeechTerms(state.speechTerms);
	Transcriber::SetLanguageMode(state.translationIndex);
	Transcriber::SelectModel(state.whisperModel);
	Transcriber::Start();

	if (!overlay.RegisterToggleHotkey()) {
		LogError("Main", "Не удалось зарегистрировать Ctrl + Alt + F8");
		MessageBoxW(overlay.VisualHandle(), L"Не удалось зарегистрировать Ctrl + Alt + F8.", L"EchoHint", MB_ICONWARNING);
		state.showMain = true;
	}

	bool prevShowMain = state.showMain;
	float prevOpacity = state.opacity;
	ApplyOverlayOpacity(overlay, state);
	overlay.SetCaptureProtection(state.hideApp);

	// Главный цикл приложения
	bool running = true;
	while (running) {
		bool toggleRequested = false;

		if (!overlay.PollEvents(toggleRequested)) {
			running = false;
			break;
		}

		if (toggleRequested) {
			state.showMain = !state.showMain;
			MarkSettingsChanged();
		}

		ImGui_ImplDX11_NewFrame();
		ImGui_ImplWin32_NewFrame();
		NewFrame();

		if (overlay.ConsumeOutsideClickFlag() || !state.showMain)
			ClosePopupsOverWindow(nullptr, false);

		// На каждом кадре собираем заново список кликабельных зон экрана.
		OverlayInputRects().clear();
		DrawOverlayUI(state);
		UpdateSettings(state);
		overlay.SetCaptureProtection(state.hideApp);

		if (!overlay.IsHotkeyReady())
			state.showMain = true;

		if (state.showMain != prevShowMain || state.opacity != prevOpacity) {
			ApplyOverlayOpacity(overlay, state);
			prevShowMain = state.showMain;
			prevOpacity = state.opacity;
		}

		Render();
		overlay.UpdateInputRegion(OverlayInputRects());
		overlay.SetMenuClickWatch(!GetCurrentContext()->OpenPopupStack.empty());
		overlay.EnsureInputVisible();

		renderer.ClearTransparent();
		ImGui_ImplDX11_RenderDrawData(GetDrawData());
		renderer.Present();

		// Удаляем временные вложения после того, как кадр с ними уже отрисовался.
		erase_if(state.pendingImages, [](AttachedImage& image) {
			if (!image.removeAfterRender) 
				return false;
			
			ReleaseAttachedImage(image);
			return true;
		});
	}

	// Корректное завершение: сохраняем настройки, ждём фоновые потоки чата, освобождаем ресурсы.
	FlushSettings(state);
	for (AttachedImage& img : state.pendingImages) {
		ReleaseAttachedImage(img);
	}

	AudioCapture::Stop();
	Transcriber::Stop();
	ShutdownChat();
	LogInfo("Main", "Приложение закончило работу");

	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	DestroyContext();

	renderer.Shutdown();
	overlay.Destroy();
	return 0;
}
