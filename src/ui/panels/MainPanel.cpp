#include "ui/panels/MainPanel.h"
#include "core/Log.h"
#include "core/AppOptions.h"
#include "core/Settings.h"
#include "ui/MonitorArea.h"
#include "ui/Widgets.h"
#include "ui/panels/AudioSourceMenu.h"
#include "ui/panels/PromptPopover.h"
#include "ui/panels/SettingsPopover.h"
#include "ui/panels/UpdatesPopover.h"

#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cfloat>
#include <cmath>


namespace {
	using namespace ImGui;
	using std::max, std::clamp;

	void DragHandleIcon(const char* id, float size, bool& manuallyPositioned) {
		InvisibleButton(id, {size, size});

		const ImVec2 iconPosition = GetItemRectMin();
		const bool isHovered = IsItemHovered();
		const bool isHeld = IsItemActive();

		if (isHovered || isHeld)
			SetMouseCursor(ImGuiMouseCursor_ResizeAll);

		static ImVec2 grabOffset{};
		const ImVec2 mousePosition = GetMousePos();

		if (IsItemClicked(ImGuiMouseButton_Left)) {
			const ImVec2 panelPosition = GetWindowPos();
			grabOffset = {mousePosition.x - panelPosition.x, mousePosition.y - panelPosition.y};
		}

		if (isHeld && IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
			manuallyPositioned = true;
			SetWindowPos({mousePosition.x - grabOffset.x, mousePosition.y - grabOffset.y});
		}

		const char* icon = "\xE2\xA0\xBF"; // Символ ⠿
		const ImVec2 textSize = CalcTextSize(icon);
		const ImVec2 textPosition = {
			iconPosition.x + (size - textSize.x) * 0.12f,
			iconPosition.y + (size - textSize.y) * 0.5f
		};

		const ImU32 color = GetColorU32(isHovered || isHeld ? ImGuiCol_Text : ImGuiCol_TextDisabled);
		GetWindowDrawList()->AddText(textPosition, color, icon);
	}

	void DrawToolbarDivider(float lineHalfHeight = 12.0f) {
		const float prevTop = GetItemRectMin().y;
		const float prevBottom = GetItemRectMax().y;
		const float centerY = (prevTop + prevBottom) * 0.5f;

		SameLine(0.0f, 10.0f);
		Dummy({1.0f, prevBottom - prevTop});

		const float x = round(GetItemRectMin().x);
		GetWindowDrawList()->AddRectFilled(
			{x, round(centerY - lineHalfHeight)},
			{x + 1.0f, round(centerY + lineHalfHeight)},
			IM_COL32(48, 51, 59, 255)
		);

		SameLine(0.0f, 10.0f);
	}

	void DrawExpandedToolbar(UiState& state, bool& manuallyPositioned) {
		const float rowTop = GetCursorPosY();

		DragHandleIcon("##window_drag_handle", 32.0f, manuallyPositioned);
		SameLine(0.0f, 0.0f);
		DrawAudioSourceDropdown(state.audio);

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1.0f);
		if (DrawToolbarButton("Выделить", ToolbarIcon::SelectText)) {
			LogInfo("MainUI", "Запуск выделения области экрана");
			state.capturingRegion = true;
		}

		SameLine(0.0f, 8.0f);
		if (DrawToolbarButton("Транскрипт", ToolbarIcon::Transcript,
							state.showTranscript ? ToolbarStyle::Active : ToolbarStyle::Normal)) {
			state.showTranscript = !state.showTranscript;
			MarkSettingsChanged();
		}

		SameLine(0.0f, 8.0f);
		if (DrawToolbarButton("Ответы ИИ", ToolbarIcon::Answers,
							state.showAnswers ? ToolbarStyle::Active : ToolbarStyle::Normal)) {
			state.showAnswers = !state.showAnswers;
			MarkSettingsChanged();
		}

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1.0f);
		DrawPromptMenu(state);

		SameLine(0.0f, 8.0f);
		DrawUpdatesMenu(state);

		SameLine(0.0f, 8.0f);
		const bool hasApiKey = state.modelIndex == 0 || !state.apiTokens[GetAiProvider(state.modelIndex)].empty();
		const ToolbarMark settingsMark = hasApiKey ? ToolbarMark::BlueDot : ToolbarMark::YellowDot;
		if (DrawToolbarButton("Настройки", ToolbarIcon::Settings, ToolbarStyle::Normal, settingsMark))
			OpenPopup("##settings_menu");

		DrawSettingsPopover(state, GetItemRectMax());

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1.0f);
		if (DrawToolbarButton("Скрыть", ToolbarIcon::Hide, ToolbarStyle::Light)) {
			state.showMain = false;
			MarkSettingsChanged();
		}
	}

	void DrawCollapsedToolbar(UiState& state, bool& manuallyPositioned) {
		DragHandleIcon("##window_drag_handle", 20.0f, manuallyPositioned);
		SameLine(0.0f, 0.0f);

		DrawCompactAudioSource(state.audio);
		DrawToolbarDivider(8.0f);

		if (DrawToolbarButton("Открыть оверлей", ToolbarIcon::None, ToolbarStyle::Gray, ToolbarMark::None)) {
			state.showMain = true;
			MarkSettingsChanged();
		}
	}
}

void DrawMainPanel(UiState& state) {
	static bool manuallyPositioned = false;

	const RECT primary = GetPrimaryMonitorArea();
	RECT area = primary;
	ImGuiWindow* previous = FindWindowByName("Main");

	if (manuallyPositioned && previous) {
		const ImVec2 center = previous->Rect().GetCenter();
		POINT point = {static_cast<LONG>(center.x), static_cast<LONG>(center.y)};
		HWND overlay = static_cast<HWND>(GetMainViewport()->PlatformHandleRaw);

		ClientToScreen(overlay, &point);
		area = GetMonitorArea(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST));
	}

	if (!manuallyPositioned)
		SetNextWindowPos({(primary.left + primary.right) * 0.5f, primary.top + 32.0f}, ImGuiCond_Always, {0.5f, 0.0f});

	SetNextWindowSizeConstraints({0.0f, 0.0f}, {static_cast<float>(area.right - area.left), FLT_MAX});

	ImGuiStyle& style = GetStyle();
	const ImGuiStyle oldStyle = style;

	style.WindowPadding = {14.0f, 8.0f};
	style.WindowRounding = 16.0f;
	style.WindowBorderSize = 1.0f;
	style.Colors[ImGuiCol_WindowBg] = ColorConvertU32ToFloat4(IM_COL32(18, 20, 27, 255));
	style.Colors[ImGuiCol_Border] = ColorConvertU32ToFloat4(IM_COL32(24, 25, 29, 255));

	constexpr ImGuiWindowFlags kPanelFlags =
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
		ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_HorizontalScrollbar;

	Begin("Main", nullptr, kPanelFlags);
	style = oldStyle;

	if (manuallyPositioned && !IsMouseDown(ImGuiMouseButton_Left)) {
		const ImVec2 pos = GetWindowPos();
		const float left = static_cast<float>(area.left);
		const float maxX = max(left, area.right - GetWindowWidth());

		SetWindowPos({clamp(pos.x, left, maxX), pos.y});
	}

	RegisterInputWindow();

	if (state.showMain) {
		DrawExpandedToolbar(state, manuallyPositioned);
	} else {
		DrawCollapsedToolbar(state, manuallyPositioned);
	}

	End();
}
