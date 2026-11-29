#include "WidgetPanel.h"
#include "core/Settings.h"
#include "imgui_internal.h"
#include "ui/MonitorArea.h"
#include "ui/UiState.h"
#include "ui/Widgets.h"
#include <string>
#include <vector>

using namespace ImGui;
using namespace WidgetPanel;
using namespace std;

namespace {
	constexpr float kPromptBarHeight = 30.0f;
	constexpr float kComposerHeight = 51.0f;
	constexpr float kActionBtnWidth = 36.0f;
	constexpr float kActionBtnHeight = 30.0f;
	constexpr float kActionBtnRounding = 12.0f;

	struct AnswerItem {
		string model;
		string latency;
		string message;
	};

	struct PromptInfo {
		const char* title;
		const char* filesBadge;
	};

	const PromptInfo kDemoPrompt = {
		"Технический ассистент",
		"2 файла"
	};

	const vector<AnswerItem> kDemoAnswers = {
		{
			"Gemini",
			"135 ms",
			"В WinAPI переключение между режимами выполняется мгновенно через SetWindowLongPtr(hwnd, "
			"GWL_EXSTYLE, ...) с добавлением или снятием флага WS_EX_TRANSPARENT."
		}
	};

	void DrawPaperclipIcon(ImDrawList* draw, ImVec2 origin, ImU32 color) {
		auto pt = [origin](float x, float y) {
			return ImVec2(origin.x + x, origin.y + y);
		};

		draw->PathLineTo(pt(9.0f, 3.0f));
		draw->PathLineTo(pt(4.0f, 8.0f));
		draw->PathBezierCubicCurveTo(pt(2.0f, 10.0f), pt(5.0f, 13.0f), pt(7.0f, 11.0f));
		draw->PathLineTo(pt(12.0f, 6.0f));
		draw->PathBezierCubicCurveTo(pt(16.0f, 2.0f), pt(10.0f, -2.0f), pt(7.0f, 1.0f));
		draw->PathLineTo(pt(1.0f, 7.0f));
		draw->PathBezierCubicCurveTo(pt(-3.0f, 12.0f), pt(4.0f, 18.0f), pt(9.0f, 13.0f));
		draw->PathLineTo(pt(14.0f, 8.0f));
		draw->PathStroke(color, 0, 1.3f);
	}

	void DrawPromptBar(const PromptInfo& info) {
		const ImVec2 pos = GetCursorScreenPos();
		const float right = GetWindowPos().x + GetWindowWidth();
		ImDrawList* draw = GetWindowDrawList();

		draw->AddRectFilled(pos, {right, pos.y + kPromptBarHeight}, IM_COL32(255, 255, 255, 5));
		draw->AddLine({pos.x, pos.y + kPromptBarHeight - 1.0f}, {right, pos.y + kPromptBarHeight - 1.0f},
					IM_COL32(255, 255, 255, 13));

		const float badgeX = right - 26.0f - Width(info.filesBadge, monoFont, 14.0f);
		Badge({badgeX, pos.y + 5.0f}, info.filesBadge);

		draw->PushClipRect(pos, {badgeX - 8.0f, pos.y + kPromptBarHeight}, true);
		Label({pos.x + 14.0f, pos.y}, kPromptBarHeight, "Промпт:", regularFont, 16.0f, muted);
		Label({pos.x + 20.0f + Width("Промпт:", regularFont, 16.0f), pos.y}, kPromptBarHeight,
			info.title, regularFont, 16.0f, text);
		draw->PopClipRect();

		Dummy({1.0f, kPromptBarHeight});
	}

	void DrawAnswerCard(const AnswerItem& item, int index) {
		PushID(index);

		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;
		const float innerWidth = ImMax(1.0f, width - 22.0f);
		const ImVec2 textStart(pos.x + 11.0f, pos.y + 32.0f);

		ImDrawList* draw = GetWindowDrawList();
		ImDrawListSplitter layers;
		layers.Split(draw, 2);

		layers.SetCurrentChannel(draw, 1);
		Label({pos.x + 11.0f, pos.y + 5.0f}, 24.0f, item.model.c_str(), monoFont, 14.0f, muted);
		Label({pos.x + width - 11.0f - Width(item.latency.c_str(), monoFont, 14.0f), pos.y + 5.0f}, 24.0f,
			item.latency.c_str(), monoFont, 14.0f, muted);

		SetCursorScreenPos(textStart);
		const float textHeight = CalcTextSize(item.message.c_str(), nullptr, false, innerWidth).y + 1.0f;

		PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 0.0f});
		PushStyleColor(ImGuiCol_FrameBg, 0u);
		InputTextMultiline("##answer", const_cast<char*>(item.message.c_str()), item.message.size() + 1,
							{innerWidth, textHeight}, ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
		PopStyleColor();
		PopStyleVar();

		RegisterInputItem();
		const float bottom = GetItemRectMax().y + 11.0f;

		layers.SetCurrentChannel(draw, 0);
		draw->AddRectFilled(pos, {pos.x + width, bottom}, IM_COL32(255, 255, 255, 10), kActionBtnRounding);
		draw->AddRect(pos, {pos.x + width, bottom}, IM_COL32(255, 255, 255, 20), kActionBtnRounding);
		layers.Merge(draw);

		SetCursorScreenPos(pos);
		Dummy({width, bottom - pos.y});

		PopID();
	}

	bool DrawAttachButton(ImVec2 pos) {
		SetCursorScreenPos(pos);
		const bool clicked = InvisibleButton("##attach", {kActionBtnWidth, kActionBtnHeight});
		RegisterInputItem();

		const bool hovered = IsItemHovered();
		ImDrawList* draw = GetWindowDrawList();
		draw->AddRectFilled(GetItemRectMin(), GetItemRectMax(),
							IM_COL32(255, 255, 255, hovered ? 38 : 13), kActionBtnRounding);
		draw->AddRect(GetItemRectMin(), GetItemRectMax(), IM_COL32(255, 255, 255, 26), kActionBtnRounding);

		DrawPaperclipIcon(draw, {pos.x + 11.0f, pos.y + 7.0f}, text);

		if (hovered)
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}

	bool DrawPromptInput(ImVec2 pos, float width, char* buffer, size_t bufferSize) {
		SetCursorScreenPos(pos);

		const char* hint = "Запрос или перетащите файлы...";
		const ImRect ink = VisibleTextBounds(buffer[0] ? buffer : hint, GetFont(), GetFontSize());
		const float paddingY = IM_ROUND(kActionBtnHeight * 0.5f - ink.GetCenter().y);

		PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
		PushStyleVar(ImGuiStyleVar_FramePadding, {12.0f, paddingY});
		PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 89));
		PushStyleColor(ImGuiCol_Border, IM_COL32(255, 255, 255, 26));

		const bool submitted = InputTextEx("##prompt", hint, buffer, static_cast<int>(bufferSize),
											{width, kActionBtnHeight}, ImGuiInputTextFlags_EnterReturnsTrue);
		RegisterInputItem();

		PopStyleColor(2);
		PopStyleVar(2);

		return submitted;
	}

	bool DrawSendButton(ImVec2 pos) {
		SetCursorScreenPos(pos);
		const bool clicked = InvisibleButton("##send", {kActionBtnWidth, kActionBtnHeight});
		RegisterInputItem();

		const bool hovered = IsItemHovered();
		GetWindowDrawList()->AddRectFilled(GetItemRectMin(), GetItemRectMax(),
											IM_COL32(255, 255, 255, hovered ? 38 : 26), kActionBtnRounding);
		Label(GetItemRectMin(), kActionBtnHeight, "→", regularFont, 18.0f, light, kActionBtnWidth);

		if (hovered)
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}

	void DrawComposer() {
		const ImVec2 pos = GetCursorScreenPos();
		const float right = GetWindowPos().x + GetWindowWidth();
		GetWindowDrawList()->AddLine(pos, {right, pos.y}, IM_COL32(255, 255, 255, 18));

		const float rowY = pos.y + 11.0f;
		const float inputLeft = pos.x + 52.0f;
		const float sendX = right - 46.0f;
		const float inputWidth = sendX - 6.0f - inputLeft;

		static char promptBuffer[1024]{};

		if (DrawAttachButton({pos.x + 10.0f, rowY})) {
			// TODO: открытие диалога выбора файлов
		}

		const bool enterPressed = DrawPromptInput({inputLeft, rowY}, inputWidth, promptBuffer, sizeof(promptBuffer));
		const bool sendClicked = DrawSendButton({sendX, rowY});

		if ((enterPressed || sendClicked) && promptBuffer[0] != '\0') {
			// TODO: отправка запроса promptBuffer
			promptBuffer[0] = '\0';
		}
	}
}

void DrawAnswersPanel(UiState& state) {
	const RECT area = GetPrimaryMonitorArea();
	const ImVec2 anchor = {area.right - 24.0f, area.top + 84.0f};
	const ImVec2 pivot = {1.0f, 0.0f};
	const ImVec2 size = {380.0f, 420.0f};

	if (BeginWidgetPanel("Ответы ИИ", anchor, pivot, size, state.showMain)) {
		const bool wasOpen = state.showAnswers;
		Header("Ответы нейросети", "2.5-flash", state.showAnswers, false);
		if (wasOpen != state.showAnswers)
			MarkSettingsChanged();

		DrawPromptBar(kDemoPrompt);

		if (BeginBody("##answers", -kComposerHeight)) {
			for (size_t i = 0; i < kDemoAnswers.size(); ++i) {
				if (i > 0)
					Dummy({0.0f, 8.0f});

				DrawAnswerCard(kDemoAnswers[i], static_cast<int>(i));
			}
		}
		EndChild();

		DrawComposer();
	}

	EndWidgetPanel();
}
