#include "ui/OverlayUI.h"
#include "imgui.h"
#include "ui/UiState.h"
#include "ui/panels/AnswersPanel.h"
#include "ui/panels/MainPanel.h"
#include "ui/panels/TranscriptPanel.h"

using namespace ImGui;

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
	if (state.showTranscript)
		DrawTranscriptPanel(state);

	if (state.showAnswers)
		DrawAnswersPanel(state);

	DrawMainPanel(state);
}
