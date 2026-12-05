#include "ui/panels/SettingsPopover.h"
#include "core/Log.h"
#include "core/AppConfig.h"
#include "core/AppOptions.h"
#include "core/Settings.h"
#include "core/Transcriber.h"
#include "ui/Widgets.h"
#include "ui/panels/PanelControls.h"

#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>


namespace {
	using namespace PanelControls;
	using namespace ImGui;
	using AppConfig::kClientVersion;
	using std::string, std::to_string, std::clamp;


	void DrawEyeIcon(ImVec2 start, ImU32 color, bool open) {
		ImDrawList* draw = GetWindowDrawList();
		const ImDrawListFlags oldFlags = draw->Flags;
		draw->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;

		auto pt = [start](float x, float y) { return ImVec2(start.x + x, start.y + y); };
		draw->AddBezierQuadratic(pt(0.5f, 6.0f), pt(6.0f, 1.0f), pt(11.5f, 6.0f), color, 1.3f);
		draw->AddBezierQuadratic(pt(0.5f, 6.0f), pt(6.0f, 11.0f), pt(11.5f, 6.0f), color, 1.3f);
		draw->AddCircleFilled(pt(6.0f, 6.0f), 1.8f, color, 12);

		if (!open)
			draw->AddLine(pt(1.5f, 10.5f), pt(10.5f, 1.5f), color, 1.4f);

		draw->Flags = oldFlags;
	}

	bool DrawRadioRow(const char* label, bool selected) {
		const float width = GetContentRegionAvail().x;
		const bool clicked = InvisibleButton(label, {width, 28.0f});
		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();
		ImDrawList* draw = GetWindowDrawList();

		const ImDrawListFlags oldFlags = draw->Flags;
		draw->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;

		if (selected || IsItemHovered())
			draw->AddRectFilled(start, end, IM_COL32(255, 255, 255, selected ? 15 : 8), 10.0f);


		const ImVec2 circleCenter = {start.x + 14.0f, (start.y + end.y) * 0.5f};
		draw->AddCircle(circleCenter, 6.0f, selected ? IM_COL32(226, 232, 240, 255) : IM_COL32(100, 116, 139, 255), 24,
						1.3f);
		if (selected)
			draw->AddCircleFilled(circleCenter, 3.0f, IM_COL32(226, 232, 240, 255), 16);

		draw->Flags = oldFlags;
		DrawPanelText({start.x + 28.0f, start.y + 7.0f}, label, 12.0f, IM_COL32(226, 232, 240, 255));

		if (IsItemHovered())
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}

	void DrawApiKeySection(UiState& state) {
		if (state.modelIndex == 0) {
			TextUnformatted("Локальная модель Ollama");
			SetNextItemWidth(-FLT_MIN);

			if (InputTextWithHint("##local_model", "Имя из ollama list", state.localModel, sizeof(state.localModel)))
				MarkSettingsChanged();

			RegisterInputItem();
			return;
		}

		string& token = state.apiTokens[GetAiProvider(state.modelIndex)];
		static bool showKey = false;
		const bool hasKey = !token.empty();
		const bool isGemini = string(GetAiProvider(state.modelIndex)) == "gemini";

		const ImVec2 rowPos = GetCursorScreenPos();
		const float availWidth = GetContentRegionAvail().x;
		DrawPanelText(rowPos, isGemini ? "API-ключ Gemini" : "API-ключ DeepSeek",
					12.0f, IM_COL32(203, 213, 225, 255));

		const char* statusText = hasKey ? "Сохранён" : "Не задан";
		const ImU32 statusColor = hasKey ? IM_COL32(52, 211, 153, 255) : IM_COL32(251, 191, 36, 255);
		const float statusWidth = GetFont()->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, statusText).x;
		GetWindowDrawList()->AddText(GetFont(), 13.0f, {rowPos.x + availWidth - statusWidth, rowPos.y},
									statusColor, statusText);
		Dummy({0.0f, 20.0f});

		constexpr float kEyeBtnWidth = 32.0f;
		const float inputWidth = availWidth - kEyeBtnWidth - 6.0f;
		const ImVec2 fieldStart = GetCursorScreenPos();

		SetNextItemWidth(inputWidth);
		PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
		PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
		PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, 6.0f});
		PushStyleColor(ImGuiCol_FrameBg, IM_COL32(10, 11, 15, 255));
		PushStyleColor(ImGuiCol_Border, IM_COL32(45, 48, 57, 255));

		const ImGuiInputTextFlags inputFlags = showKey ? ImGuiInputTextFlags_None : ImGuiInputTextFlags_Password;
		const float fieldHeight = GetFrameHeight();
		const ImVec2 fieldEnd(fieldStart.x + inputWidth, fieldStart.y + fieldHeight);

		GetWindowDrawList()->AddRectFilled(fieldStart, fieldEnd, GetColorU32(ImGuiCol_FrameBg), 10.0f);
		GetWindowDrawList()->AddRect(fieldStart, fieldEnd, GetColorU32(ImGuiCol_Border), 10.0f);

		PushClipRect({fieldStart.x + 8.0f, fieldStart.y + 1.0f}, {fieldEnd.x - 8.0f, fieldEnd.y - 1.0f}, true);
		if (InputTextWithHint(isGemini ? "##gemini_key" : "##api_key", "API-ключ", &token, inputFlags))
			MarkSettingsChanged();

		RegisterInputItem();
		PopClipRect();

		PopStyleColor(2);
		PopStyleVar(3);

		SameLine(0.0f, 6.0f);
		if (InvisibleButton("##toggle_key_eye", {kEyeBtnWidth, fieldHeight}))
			showKey = !showKey;

		RegisterInputItem();

		const ImVec2 eyeMin = GetItemRectMin();
		const ImVec2 eyeMax = GetItemRectMax();
		GetWindowDrawList()->AddRectFilled(eyeMin, eyeMax, IM_COL32(255, 255, 255, IsItemHovered() ? 38 : 15), 10.0f);
		DrawEyeIcon({eyeMin.x + 10.0f, eyeMin.y + (fieldHeight - 12.0f) * 0.5f}, IM_COL32(203, 213, 225, 255), showKey);

		if (IsItemHovered())
			SetMouseCursor(ImGuiMouseCursor_Hand);
	}

	void DrawOpacitySlider(UiState& state) {
		const ImVec2 rowPos = GetCursorScreenPos();
		const float availWidth = GetContentRegionAvail().x;
		DrawPanelText(rowPos, "Прозрачность виджетов", 12.0f, IM_COL32(148, 163, 184, 255));

		const string pctText = to_string(static_cast<int>(round(state.opacity * 100.0f))) + "%";
		const float pctWidth = GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, pctText.c_str()).x;
		GetWindowDrawList()->AddText(GetFont(), 14.0f, {rowPos.x + availWidth - pctWidth, rowPos.y},
									IM_COL32(226, 232, 240, 255), pctText.c_str());
		Dummy({0.0f, 18.0f});

		constexpr float kMinOpacity = 0.35f;
		constexpr float kMaxOpacity = 1.0f;
		constexpr float kTrackHeight = 4.0f;
		constexpr float kKnobRadius = 6.0f;

		InvisibleButton("##opacity_slider", {availWidth, 16.0f});
		RegisterInputItem();

		if (IsItemActive()) {
			const float usableWidth = availWidth - kKnobRadius * 2.0f;
			const float t = clamp((GetMousePos().x - GetItemRectMin().x - kKnobRadius) / usableWidth, 0.0f, 1.0f);
			const float nextOpacity = round((kMinOpacity + t * (kMaxOpacity - kMinOpacity)) * 100.0f) / 100.0f;
			if (nextOpacity != state.opacity) {
				state.opacity = nextOpacity;
				MarkSettingsChanged();
			}
		}

		const ImVec2 start = GetItemRectMin();
		const float centerY = start.y + 8.0f;
		const float t = clamp((state.opacity - kMinOpacity) / (kMaxOpacity - kMinOpacity), 0.0f, 1.0f);
		const float knobX = start.x + kKnobRadius + t * (availWidth - kKnobRadius * 2.0f);

		ImDrawList* draw = GetWindowDrawList();
		const ImDrawListFlags oldFlags = draw->Flags;
		draw->Flags |= ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AntiAliasedLines;

		draw->AddRectFilled(
			{start.x, centerY - kTrackHeight * 0.5f},
			{start.x + availWidth, centerY + kTrackHeight * 0.5f},
			IM_COL32(255, 255, 255, 30), 99.0f
		);
		draw->AddCircleFilled(
			{knobX, centerY}, kKnobRadius,
			(IsItemHovered() || IsItemActive()) ? IM_COL32(255, 255, 255, 255) : IM_COL32(226, 232, 240, 255), 16
		);

		draw->Flags = oldFlags;
		if (IsItemHovered() || IsItemActive())
			SetMouseCursor(ImGuiMouseCursor_Hand);
	}

	void DrawWhisperModel(UiState& state) {
		static std::vector<string> models;
		TextUnformatted("Модель транскрибера");
		SetNextItemWidth(-FLT_MIN);
		const char* preview = state.whisperModel.empty() ? "Автовыбор" : state.whisperModel.c_str();
		if (!BeginCombo("##whisper_model", preview)) {
			RegisterInputItem();
			return;
		}
		RegisterInputWindow();
		if (IsWindowAppearing()) {
			models = Transcriber::InstalledModels();
			models.insert(models.begin(), "");
		}
		for (const auto& model : models) {
			if (Selectable(model.empty() ? "Автовыбор" : model.c_str(), state.whisperModel == model)) {
				state.whisperModel = model;
				Transcriber::SelectModel(model);
				MarkSettingsChanged();
			}
			RegisterInputItem();
		}
		EndCombo();
	}

	void DrawModelAndTranslationSection(UiState& state, float availWidth) {
		const float modelWidth = CalcComboWidth(GetAiModels());
		const float translationWidth = CalcComboWidth(GetTranslationOptions());
		const bool stacked = (modelWidth + translationWidth + 8.0f) > availWidth;
		const float colWidth = stacked ? availWidth : modelWidth;
		const ImVec2 gridStart = GetCursorScreenPos();

		DrawPanelText(gridStart, "Модель ИИ", 11.0f, IM_COL32(148, 163, 184, 255));
		SetCursorScreenPos({gridStart.x, gridStart.y + 16.0f});

		if (DrawComboBox("##model_combo", GetAiModel(state.modelIndex).label, colWidth))
			OpenPopup("##model_select");

		const ImVec2 modelAnchor = {GetItemRectMin().x, GetItemRectMax().y + 4.0f};
		const ImVec2 translationPos = stacked
										? GetCursorScreenPos()
										: ImVec2(gridStart.x + colWidth + 8.0f, gridStart.y);
		const float transWidth = stacked ? availWidth : (availWidth - colWidth - 8.0f);
		DrawPanelText(translationPos, "Язык речи", 11.0f, IM_COL32(148, 163, 184, 255));
		SetCursorScreenPos({translationPos.x, translationPos.y + 16.0f});

		if (DrawComboBox("##trans_combo", GetTranslationOption(state.translationIndex).label, transWidth))
			OpenPopup("##trans_select");

		const ImVec2 transAnchor = {GetItemRectMin().x, GetItemRectMax().y + 4.0f};

		DrawSelectPopup("##model_select", modelAnchor, colWidth, GetAiModels(), state.modelIndex, MarkSettingsChanged);
		DrawSelectPopup("##trans_select", transAnchor, transWidth, GetTranslationOptions(), state.translationIndex,
						MarkSettingsChanged);

		DrawWhisperModel(state);

		TextUnformatted("Термины для распознавания");
		SetNextItemWidth(-FLT_MIN);
		if (InputTextWithHint("##speech_terms", "Например: C++, WinAPI, WASAPI", &state.speechTerms)) {
			Transcriber::SetSpeechTerms(state.speechTerms);
			MarkSettingsChanged();
		}
		RegisterInputItem();
	}

	void DrawVersionAndChannelSection(UiState& state, float availWidth) {
		const ImVec2 verPos = GetCursorScreenPos();
		DrawPanelText(verPos, "Версия клиента", 11.0f, IM_COL32(148, 163, 184, 255));

		const string buildLabel = string(kClientVersion) + " (x64 DirectX 11)";
		GetWindowDrawList()->AddText(GetFont(), 14.0f, {verPos.x, verPos.y + 15.0f},
									IM_COL32(226, 232, 240, 255), buildLabel.c_str());

		const char* checkText = state.checkingUpdates ? "Поиск..." : "Проверить";
		const float checkBtnWidth = GetFont()->CalcTextSizeA(17.0f, FLT_MAX, 0.0f, checkText).x + 20.0f;
		SetCursorScreenPos({verPos.x + availWidth - checkBtnWidth, verPos.y + 4.0f});

		if (InvisibleButton("##check_updates", {checkBtnWidth, 26.0f}))
			state.checkingUpdates = !state.checkingUpdates;

		GetWindowDrawList()->AddRectFilled(GetItemRectMin(), GetItemRectMax(),
											IM_COL32(255, 255, 255, IsItemHovered() ? 38 : 18), 8.0f);
		DrawPanelText({GetItemRectMin().x + 10.0f, GetItemRectMin().y + 6.0f}, checkText, 12.0f,
					IM_COL32(226, 232, 240, 255));

		if (IsItemHovered())
			SetMouseCursor(ImGuiMouseCursor_Hand);

		SetCursorScreenPos({verPos.x, verPos.y + 38.0f});

		const ImVec2 chanPos = GetCursorScreenPos();
		DrawPanelText({chanPos.x, chanPos.y + 6.0f}, "Канал обновлений", 12.0f, IM_COL32(148, 163, 184, 255));

		const float chanWidth = CalcComboWidth(GetUpdateChannels(), 148.0f);
		SetCursorScreenPos({chanPos.x + availWidth - chanWidth, chanPos.y});

		if (DrawComboBox("##channel_combo", GetUpdateChannel(state.updateChannel).label, chanWidth))
			OpenPopup("##channel_select");

		const ImVec2 chanAnchor = {GetItemRectMin().x, GetItemRectMax().y + 4.0f};
		DrawSelectPopup("##channel_select", chanAnchor, chanWidth, GetUpdateChannels(), state.updateChannel,
						MarkSettingsChanged);
	}
}

void DrawSettingsPopover(UiState& state, ImVec2 buttonEnd) {
	static double openedAt = 0.0;
	if (!IsPopupOpen("##settings_menu")) {
		openedAt = GetTime();
		return;
	}

	const float progress = clamp(static_cast<float>((GetTime() - openedAt) / 0.16), 0.0f, 1.0f);
	const float remaining = 1.0f - progress;
	const float offsetY = 8.0f * remaining * remaining * remaining;

	constexpr float kMenuWidth = 340.0f;
	SetNextWindowPos({buttonEnd.x - kMenuWidth, buttonEnd.y + 8.0f - offsetY});
	SetNextWindowSize({kMenuWidth, 0.0f}, ImGuiCond_Always);

	ImGuiStyle& style = GetStyle();
	const ImGuiStyle oldStyle = style;

	style.PopupRounding = 16.0f;
	style.PopupBorderSize = 1.0f;
	style.WindowPadding = {14.0f, 12.0f};
	style.ItemSpacing = {0.0f, 4.0f};
	style.Colors[ImGuiCol_PopupBg] = ColorConvertU32ToFloat4(IM_COL32(18, 20, 28, 250));
	style.Colors[ImGuiCol_Border] = ColorConvertU32ToFloat4(IM_COL32(34, 36, 43, 255));

	if (BeginPopup("##settings_menu", ImGuiWindowFlags_NoMove)) {
		RegisterInputWindow();
		const float availWidth = GetContentRegionAvail().x;

		const ImVec2 headerPos = GetCursorScreenPos();
		GetWindowDrawList()->AddText(GetFont(), 16.0f, headerPos, IM_COL32(241, 245, 249, 255),
									"Настройки оверлея и API");

		SetCursorScreenPos({headerPos.x + availWidth - 20.0f, headerPos.y - 2.0f});
		if (InvisibleButton("##close_settings", {20.0f, 20.0f}))
			CloseCurrentPopup();

		GetWindowDrawList()->AddText(GetFont(), 15.0f, {headerPos.x + availWidth - 15.0f, headerPos.y},
									IsItemHovered() ? IM_COL32(255, 255, 255, 255) : IM_COL32(148, 163, 184, 255),
									"✕");
		if (IsItemHovered())
			SetMouseCursor(ImGuiMouseCursor_Hand);

		SetCursorScreenPos({headerPos.x, headerPos.y + 24.0f});
		DrawSectionDivider();

		DrawApiKeySection(state);
		Dummy({0.0f, 6.0f});
		DrawModelAndTranslationSection(state, availWidth);
		DrawSectionDivider();

		DrawPanelText(GetCursorScreenPos(), "Режим при скрытом оверлее",
					11.0f, IM_COL32(148, 163, 184, 255));
		Dummy({0.0f, 18.0f});

		if (DrawRadioRow("Только просмотр (клики сквозь)", state.pinnedMode == PinnedMode::ViewOnly)) {
			state.pinnedMode = PinnedMode::ViewOnly;
			LogInfo("SettingsUI", "Режим свёрнутого оверлея: только просмотр");
			MarkSettingsChanged();
		}
		if (DrawRadioRow("Полностью функциональный", state.pinnedMode == PinnedMode::Functional)) {
			state.pinnedMode = PinnedMode::Functional;
			LogInfo("SettingsUI", "Режим свёрнутого оверлея: функциональный");
			MarkSettingsChanged();
		}

		DrawSectionDivider();
		DrawOpacitySlider(state);
		DrawSectionDivider();
		DrawVersionAndChannelSection(state, availWidth);

		EndPopup();
	}

	style = oldStyle;
}
