#include "ui/OverlayUI.h"
#include "imgui.h"
#include "Widgets.h"
#include "panels/ScreenCapture.h"
#include "ui/UiState.h"
#include "ui/panels/AnswersPanel.h"
#include "ui/panels/MainPanel.h"
#include "ui/panels/TranscriptPanel.h"
#include <algorithm>
#include <cmath>
#include <utility>


using namespace ImGui;


namespace {
	void DrawRegionCaptureOverlay(UiState& state) {
		static bool dragging = false;
		static ImVec2 startPos{};

		const ImGuiViewport* viewport = GetMainViewport();
		SetNextWindowPos(viewport->Pos);
		SetNextWindowSize(viewport->Size);

		constexpr ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoBackground;

		if (!Begin("##region_capture", nullptr, flags)) {
			End();
			return;
		}

		// Весь экран перехватывает мышь на время выделения
		OverlayInputRects().push_back({
			viewport->Pos, {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y}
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
		}

		ImDrawList* draw = GetWindowDrawList();
		const ImU32 dimColor = IM_COL32(0, 0, 0, 105);

		if (!dragging) {
			draw->AddRectFilled(viewport->Pos, {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y},
								dimColor);
		} else {
			const float minX = std::min(startPos.x, mouse.x);
			const float minY = std::min(startPos.y, mouse.y);
			const float maxX = std::max(startPos.x, mouse.x);
			const float maxY = std::max(startPos.y, mouse.y);

			// Затемнение вокруг выделенной области (4 прямоугольника)
			const ImVec2 vpMax = {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y};
			draw->AddRectFilled(viewport->Pos, {vpMax.x, minY}, dimColor);
			draw->AddRectFilled({viewport->Pos.x, maxY}, vpMax, dimColor);
			draw->AddRectFilled({viewport->Pos.x, minY}, {minX, maxY}, dimColor);
			draw->AddRectFilled({maxX, minY}, {vpMax.x, maxY}, dimColor);

			// Рамка выделения
			const ImDrawListFlags oldFlags = draw->Flags;
			draw->Flags |= ImDrawListFlags_AntiAliasedLines;
			draw->AddRect({minX, minY}, {maxX, maxY}, IM_COL32(52, 211, 153, 255), 4.0f, 0, 1.5f);
			draw->Flags = oldFlags;

			// Плашка с размером в пикселях рядом с рамкой
			const int w = static_cast<int>(round(maxX - minX));
			const int h = static_cast<int>(round(maxY - minY));
			if (w >= 8 && h >= 8) {
				char sizeLabel[32]{};
				snprintf(sizeLabel, sizeof(sizeLabel), "%d × %d", w, h);
				const ImVec2 textSize = GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, sizeLabel);
				const ImVec2 badgePos = {minX, std::max(viewport->Pos.y + 8.0f, minY - textSize.y - 10.0f)};
				draw->AddRectFilled(badgePos, {badgePos.x + textSize.x + 14.0f, badgePos.y + textSize.y + 6.0f},
									IM_COL32(18, 20, 28, 240), 6.0f);
				draw->AddText(GetFont(), 14.0f, {badgePos.x + 7.0f, badgePos.y + 3.0f}, IM_COL32(52, 211, 153, 255),
							sizeLabel);
			}

			// Отпустили ЛКМ -> делаем снимок и прикрепляем в панель ИИ
			if (IsMouseReleased(ImGuiMouseButton_Left)) {
				dragging = false;
				state.capturingRegion = false;

				RECT captureRect{
					static_cast<LONG>(round(minX)),
					static_cast<LONG>(round(minY)),
					static_cast<LONG>(round(maxX)),
					static_cast<LONG>(round(maxY))
				};

				AttachedImage shot;
				if (CaptureScreenRegionToPng(captureRect, shot)) {
					state.pendingImages.push_back(std::move(shot));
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

	style.AntiAliasedFill = false;
	style.AntiAliasedLines = false;
}

void DrawOverlayUI(UiState& state) {
	if (state.capturingRegion) {
		DrawRegionCaptureOverlay(state);
		return;
	}

	if (state.showTranscript)
		DrawTranscriptPanel(state);

	if (state.showAnswers)
		DrawAnswersPanel(state);

	if (!state.showMain && state.pinnedMode == PinnedMode::ViewOnly)
		OverlayInputRects().clear();

	DrawMainPanel(state);
}
