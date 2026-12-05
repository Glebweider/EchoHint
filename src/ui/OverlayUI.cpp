#include "ui/OverlayUI.h"
#include "core/Log.h"
#include "ui/Widgets.h"
#include "ui/panels/AnswersPanel.h"
#include "ui/panels/MainPanel.h"
#include "ui/panels/ScreenCapture.h"
#include "ui/panels/TranscriptPanel.h"
#include "core/Transcriber.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <windows.h>

namespace {
	using namespace ImGui;
	using std::min, std::max, std::move;

	// Полноэкранный режим выделения области (как "Ножницы" в Windows).
	void DrawRegionCaptureOverlay(UiState& state) {
		static bool dragging = false;
		static ImVec2 startPos{};
		static POINT startScreenPos{};

		const ImGuiViewport* viewport = GetMainViewport();
		SetNextWindowPos(viewport->Pos);
		SetNextWindowSize(viewport->Size);

		constexpr ImGuiWindowFlags kFlags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoBackground;

		if (!Begin("##region_capture", nullptr, kFlags)) {
			End();
			return;
		}

		// На время выделения весь экран перехватывает мышь.
		OverlayInputRects().push_back({
			viewport->Pos,
			{viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y}
		});

		SetMouseCursor(ImGuiMouseCursor_None);
		SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_CROSS)));

		if (IsKeyPressed(ImGuiKey_Escape)) {
			dragging = false;
			state.capturingRegion = false;
			End();
			return;
		}

		const ImVec2 mouse = GetMousePos();
		if (!dragging && IsMouseClicked(ImGuiMouseButton_Left)) {
			dragging = true;
			startPos = mouse;
			GetCursorPos(&startScreenPos);
		}

		ImDrawList* draw = GetWindowDrawList();
		constexpr ImU32 kDimColor = IM_COL32(0, 0, 0, 105);
		const ImVec2 vpMax = {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y};

		if (!dragging) {
			draw->AddRectFilled(viewport->Pos, vpMax, kDimColor);
		} else {
			const float minX = min(startPos.x, mouse.x);
			const float minY = min(startPos.y, mouse.y);
			const float maxX = max(startPos.x, mouse.x);
			const float maxY = max(startPos.y, mouse.y);

			// Затемняем экран вокруг рамки 4 прямоугольниками.
			draw->AddRectFilled(viewport->Pos, {vpMax.x, minY}, kDimColor);
			draw->AddRectFilled({viewport->Pos.x, maxY}, vpMax, kDimColor);
			draw->AddRectFilled({viewport->Pos.x, minY}, {minX, maxY}, kDimColor);
			draw->AddRectFilled({maxX, minY}, {vpMax.x, maxY}, kDimColor);

			const ImDrawListFlags oldFlags = draw->Flags;
			draw->Flags |= ImDrawListFlags_AntiAliasedLines;
			draw->AddRect({minX, minY}, {maxX, maxY}, IM_COL32(52, 211, 153, 255), 4.0f, 0, 1.5f);
			draw->Flags = oldFlags;

			// Плашка с размерами области в пикселях.
			const int w = static_cast<int>(round(maxX - minX));
			const int h = static_cast<int>(round(maxY - minY));
			if (w >= 8 && h >= 8) {
				char sizeLabel[32]{};
				snprintf(sizeLabel, sizeof(sizeLabel), "%d × %d", w, h);
				const ImVec2 textSize = GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, sizeLabel);
				const ImVec2 badgePos = {minX, max(viewport->Pos.y + 8.0f, minY - textSize.y - 10.0f)};
				draw->AddRectFilled(badgePos, {badgePos.x + textSize.x + 14.0f, badgePos.y + textSize.y + 6.0f},
									IM_COL32(18, 20, 28, 240), 6.0f);
				draw->AddText(GetFont(), 14.0f, {badgePos.x + 7.0f, badgePos.y + 3.0f},
							IM_COL32(52, 211, 153, 255), sizeLabel);
			}

			// При отпускании ЛКМ берём прямые экранные координаты через GetCursorPos —
			// они всегда совпадают с координатами виртуального экрана для BitBlt(GetDC(nullptr), ...).
			if (IsMouseReleased(ImGuiMouseButton_Left)) {
				dragging = false;
				state.capturingRegion = false;

				POINT endScreenPos{};
				GetCursorPos(&endScreenPos);

				RECT captureRect{
					min(startScreenPos.x, endScreenPos.x),
					min(startScreenPos.y, endScreenPos.y),
					max(startScreenPos.x, endScreenPos.x),
					max(startScreenPos.y, endScreenPos.y)
				};

				AttachedImage shot;
				if (CaptureScreenRegionToPng(captureRect, shot)) {
					LogInfo("Overlay", "Захват готов");
					state.pendingImages.push_back(move(shot));
					state.showAnswers = true;
				}
			}
		}

		const char* hint = "Выделите область на экране (ESC — отмена)";
		const ImVec2 hintSize = GetFont()->CalcTextSizeA(15.0f, FLT_MAX, 0.0f, hint);
		const float pillW = hintSize.x + 28.0f;
		const float pillX = viewport->Pos.x + (viewport->Size.x - pillW) * 0.5f;
		const float pillY = viewport->Pos.y + 68.0f;

		draw->AddRectFilled({pillX, pillY}, {pillX + pillW, pillY + 30.0f}, IM_COL32(18, 20, 28, 240), 99.0f);
		draw->AddRect({pillX, pillY}, {pillX + pillW, pillY + 30.0f}, IM_COL32(255, 255, 255, 35), 99.0f);
		draw->AddText(GetFont(), 15.0f, {pillX + 14.0f, pillY + 7.0f}, IM_COL32(226, 232, 240, 255), hint);

		End();
	}
}

void SetupOverlayStyle() {
	StyleColorsDark();

	ImGuiStyle& style = GetStyle();
	style.WindowRounding = 8.0f;
	style.WindowBorderSize = 1.0f;
	style.WindowPadding = {14.0f, 12.0f};
	style.ItemSpacing = {8.0f, 8.0f};

	style.Colors[ImGuiCol_WindowBg] = ColorConvertU32ToFloat4(IM_COL32(18, 20, 27, 255));
	style.Colors[ImGuiCol_Border] = ColorConvertU32ToFloat4(IM_COL32(24, 25, 29, 255));
	style.Colors[ImGuiCol_TitleBg] = ColorConvertU32ToFloat4(IM_COL32(28, 31, 38, 255));
	style.Colors[ImGuiCol_TitleBgActive] = ColorConvertU32ToFloat4(IM_COL32(38, 41, 48, 255));

	style.AntiAliasedFill = true;
	style.AntiAliasedLines = true;
}

void DrawOverlayUI(UiState& state) {
	Transcriber::SetLanguageMode(state.translationIndex);
	UpdateChatRequests(state);

	if (state.capturingRegion) {
		DrawRegionCaptureOverlay(state);
		return;
	}

	if (state.showTranscript)
		DrawTranscriptPanel(state);
	if (state.showAnswers)
		DrawAnswersPanel(state);

	// Если оверлей свёрнут в режим ViewOnly, очищаем кликабельные зоны виджетов — остаётся кликабельной только шапка MainPanel.
	if (!state.showMain && state.pinnedMode == PinnedMode::ViewOnly)
		OverlayInputRects().clear();

	DrawMainPanel(state);
}
