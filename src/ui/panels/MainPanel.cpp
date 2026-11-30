#include "UpdatesPopover.h"
#include "core/AppConfig.h"
#include "PromptPopover.h"
#include "core/AudioSources.h"
#include "core/Settings.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ui/MonitorArea.h"
#include "ui/OverlayUI.h"
#include "ui/Widgets.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "core/AppOptions.h"


using namespace ImGui;
using namespace std;


namespace {
	vector<AudioSource> applications;
	vector<AudioSource> outputDevices;


	void DrawSectionDivider() {
		Dummy({0.0f, 6.0f});
		const ImVec2 pos = GetCursorScreenPos();
		GetWindowDrawList()->AddLine(pos, {pos.x + GetContentRegionAvail().x, pos.y}, IM_COL32(34, 36, 43, 255));
		Dummy({0.0f, 6.0f});
	}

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
			grabOffset = {
				mousePosition.x - panelPosition.x,
				mousePosition.y - panelPosition.y
			};
		}

		if (isHeld && IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
			manuallyPositioned = true;
			SetWindowPos({
				mousePosition.x - grabOffset.x,
				mousePosition.y - grabOffset.y
			});
		}

		const char* icon = "\xE2\xA0\xBF"; // ⠿
		const ImVec2 textSize = CalcTextSize(icon);
		const ImVec2 textPosition = {
			iconPosition.x + (size - textSize.x) * 0.12f,
			iconPosition.y + (size - textSize.y) * 0.5f
		};

		const ImU32 color = GetColorU32(isHovered || isHeld ? ImGuiCol_Text : ImGuiCol_TextDisabled);
		GetWindowDrawList()->AddText(textPosition, color, icon);
	}

	void DrawPanelText(ImVec2 position, const char* text, float size, ImU32 color) {
		const float fontSize = (size >= 12.0f) ? 17.0f : 14.0f;
		position.y -= (fontSize - size) * 0.5f;
		GetWindowDrawList()->AddText(GetFont(), fontSize, position, color, text);
	}

	void DrawMenuCaption(const char* text) {
		const ImVec2 start = GetCursorScreenPos();
		DrawPanelText({start.x + 8, start.y + 2}, text, 11.0f, IM_COL32(148, 163, 184, 255));
		Dummy({0, 16});
	}

	bool DrawMenuRow(const char* name, const char* detail, bool selected) {
		const bool clicked = InvisibleButton(name, {GetContentRegionAvail().x, 32});
		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();

		if (selected || IsItemHovered()) {
			const ImU32 background = selected
										? IM_COL32(39, 41, 48, 255)
										: IM_COL32(31, 33, 40, 255);
			GetWindowDrawList()->AddRectFilled(start, end, background, 10.0f);
		}

		ImDrawList* drawing = GetWindowDrawList();
		const float detailSize = 14.0f;
		const float detailWidth = GetFont()->CalcTextSizeA(detailSize, FLT_MAX, 0, detail).x;
		const float detailX = end.x - 10 - detailWidth;
		const float nameRight = detail[0] ? detailX - 8 : end.x - 10;

		drawing->PushClipRect(start, {nameRight, end.y}, true);
		DrawPanelText({start.x + 10, start.y + 9}, name, 13.0f,
					selected ? IM_COL32(241, 245, 249, 255) : IM_COL32(203, 213, 225, 255));
		drawing->PopClipRect();

		drawing->AddText(GetFont(), detailSize, {detailX, start.y + 9},
						selected ? IM_COL32(52, 211, 153, 255) : IM_COL32(148, 163, 184, 255), detail);

		return clicked;
	}

	void DrawOutputDeviceDropdown(AudioState& audio) {
		auto& selectedSource = audio.selectedSource;
		static bool listOpen = false;

		if (IsWindowAppearing())
			listOpen = false;

		DrawMenuCaption("Выбор устройства вывода (Loopback)");
		if (InvisibleButton("##output_device", {GetContentRegionAvail().x, 30}))
			listOpen = !listOpen;

		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();
		ImDrawList* drawing = GetWindowDrawList();
		const bool hovered = IsItemHovered();

		drawing->AddRectFilled(start, end,
								hovered ? IM_COL32(20, 22, 29, 255) : IM_COL32(10, 11, 15, 255), 10);
		drawing->AddRect(start, end,
						listOpen ? IM_COL32(51, 90, 77, 255) : IM_COL32(45, 48, 57, 255), 10);

		const char* label = selectedSource && selectedSource->type == AudioSourceType::OutputDevice
								? selectedSource->name.c_str()
								: "Устройство вывода...";

		drawing->PushClipRect(start, {end.x - 28, end.y}, true);
		DrawPanelText({start.x + 12, start.y + 8}, label, 12, IM_COL32(221, 226, 234, 255));
		drawing->PopClipRect();
		DrawArrow({end.x - 15, start.y + 15}, IM_COL32(148, 158, 174, 255), listOpen);

		if (!listOpen)
			return;

		if (outputDevices.empty()) {
			TextDisabled("Нет устройств вывода");
			return;
		}

		const int rows = min<int>(4, static_cast<int>(outputDevices.size()));
		const float height = rows * 32.0f + (rows - 1) * GetStyle().ItemSpacing.y;
		if (BeginChild("##output_device_list", {0, height})) {
			for (const AudioSource& device : outputDevices) {
				const bool selected = selectedSource
					&& selectedSource->type == AudioSourceType::OutputDevice
					&& selectedSource->deviceId == device.deviceId;

				PushID(&device);
				const bool clicked = DrawMenuRow(device.name.c_str(), "", selected);
				PopID();

				if (clicked) {
					selectedSource = device;
					listOpen = false;
					break;
				}
			}
		}
		EndChild();
	}

	string FormatSourceLabel(const optional<AudioSource>& selectedSource) {
		const string_view sourceName = selectedSource ? selectedSource->name.c_str() : "Источник";

		size_t endByte = 0;
		int letters = 0;
		while (endByte < sourceName.size() && letters < 32) {
			++endByte;
			while (endByte < sourceName.size() && (sourceName[endByte] & 0xC0) == 0x80) {
				++endByte;
			}
			++letters;
		}

		string label(sourceName.substr(0, endByte));
		if (endByte < sourceName.size())
			label += "…";

		return label;
	}

	void DrawAudioWave(ImVec2 start, float centerY) {
		ImDrawList* drawing = GetWindowDrawList();
		const float time = static_cast<float>(GetTime());
		const float bottom = round(centerY + 5.0f);

		for (int i = 0; i < 3; ++i) {
			const float wave = sin(time * 6.5f - i * 1.2f);
			const float height = 6.5f + wave * 3.5f;
			const float x = start.x + i * 4.0f;

			drawing->AddRectFilled(
				{x, bottom - height}, {x + 2.0f, bottom},
				IM_COL32(52, 211, 153, 255), 1.0f
			);
		}
	}

	void DrawCompactAudioSource(const AudioState& audio) {
		const string buttonText = FormatSourceLabel(audio.selectedSource);
		constexpr float textSize = 16.5f;
		constexpr float height = 20.0f;

		ImFont* font = GetFont();
		const ImVec2 textDim = font->CalcTextSizeA(textSize, 10000.0f, 0, buttonText.c_str());
		const float waveWidth = 10.0f;
		const float gap = 8.0f;
		const float width = round(waveWidth + gap + textDim.x);

		Dummy({width, height});

		const ImVec2 start = GetItemRectMin();
		const float centerY = start.y + height * 0.5f;

		DrawAudioWave(start, centerY);

		const float textX = round(start.x + waveWidth + gap);
		const float textY = round(centerY - textDim.y * 0.5f) - 1.0f;
		GetWindowDrawList()->AddText(font, textSize, {textX, textY},
									IM_COL32(221, 226, 233, 255), buttonText.c_str());
	}

	void DrawAppDropdown(AudioState& audio) {
		auto& selectedSource = audio.selectedSource;
		static double menuOpenedAt = 0.0;

		const string buttonText = FormatSourceLabel(selectedSource);
		const float textSize = 17.0f;
		const float textWidth = GetFont()->CalcTextSizeA(textSize, 10000.0f, 0, buttonText.c_str()).x;

		if (InvisibleButton("##application_button", {30.0f + textWidth + 28.0f, 32.0f})) {
			applications = GetRunningApplications();
			outputDevices = GetOutputDevices();

			menuOpenedAt = GetTime();
			OpenPopup("##application_menu");
		}

		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();
		const bool hovered = IsItemHovered();
		ImDrawList* drawing = GetWindowDrawList();

		drawing->AddRectFilled(start, end,
								hovered ? IM_COL32(20, 48, 42, 255) : IM_COL32(17, 36, 37, 255), 12);
		drawing->AddRect(start, end, IM_COL32(53, 91, 82, 255), 12);

		DrawAudioWave({start.x + 12.0f, start.y}, start.y + 16.0f);

		drawing->AddText(GetFont(), textSize,
						{start.x + 30.0f, start.y + (32.0f - textSize) * 0.5f},
						IM_COL32(209, 250, 229, 255), buttonText.c_str());

		const bool menuOpen = IsPopupOpen("##application_menu");
		DrawArrow({end.x - 17, start.y + 16}, IM_COL32(110, 220, 183, 255), menuOpen);

		if (!menuOpen)
			return;

		float progress = static_cast<float>((GetTime() - menuOpenedAt) / 0.16);
		progress = clamp(progress, 0.0f, 1.0f);

		const float remaining = 1.0f - progress;
		const float offsetY = 8.0f * remaining * remaining * remaining;

		SetNextWindowPos({start.x, end.y + 8.0f - offsetY});

		constexpr float menuWidth = 258.0f;
		SetNextWindowSize({menuWidth, 0.0f}, ImGuiCond_Always);

		ImGuiStyle& style = GetStyle();
		const ImGuiStyle oldStyle = style;

		style.PopupRounding = 15;
		style.PopupBorderSize = 1;
		style.WindowPadding = {11, 10};
		style.ItemSpacing = {0, 4};
		style.Colors[ImGuiCol_PopupBg] = ColorConvertU32ToFloat4(IM_COL32(18, 20, 27, 255));
		style.Colors[ImGuiCol_Border] = ColorConvertU32ToFloat4(IM_COL32(24, 25, 29, 255));
		style.Colors[ImGuiCol_Separator] = ColorConvertU32ToFloat4(IM_COL32(34, 36, 43, 255));

		if (BeginPopup("##application_menu", ImGuiWindowFlags_NoMove)) {
			RegisterInputWindow();
			DrawMenuCaption("Целевое приложение");
			Separator();

			ImGuiStyle& listStyle = GetStyle();
			listStyle.ScrollbarSize = 5.0f;
			listStyle.ScrollbarRounding = 3.0f;
			listStyle.GrabMinSize = 22.0f;
			listStyle.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
			listStyle.Colors[ImGuiCol_ScrollbarGrab] = ColorConvertU32ToFloat4(IM_COL32(62, 66, 77, 255));
			listStyle.Colors[ImGuiCol_ScrollbarGrabHovered] = ColorConvertU32ToFloat4(IM_COL32(89, 95, 109, 255));
			listStyle.Colors[ImGuiCol_ScrollbarGrabActive] = ColorConvertU32ToFloat4(IM_COL32(112, 120, 135, 255));

			const int visibleRows = clamp(static_cast<int>(applications.size()), 1, 4);
			const float listHeight = visibleRows * 32.0f + (visibleRows - 1) * listStyle.ItemSpacing.y;

			bool applicationChosen = false;
			if (BeginChild("##application_list", {0, listHeight})) {
				if (applications.empty())
					TextDisabled("Пока нет приложений со звуком");

				for (const AudioSource& app : applications) {
					const bool selected = selectedSource
						&& selectedSource->type == AudioSourceType::Application
						&& selectedSource->processId == app.processId;

					const string detail = selected ? "Выбрано" : "PID " + to_string(app.processId);

					PushID(static_cast<int>(app.processId));
					const bool clicked = DrawMenuRow(app.name.c_str(), detail.c_str(), selected);
					PopID();

					if (clicked) {
						selectedSource = app;
						applicationChosen = true;
						break;
					}
				}
			}
			EndChild();

			if (applicationChosen)
				CloseCurrentPopup();

			Separator();
			DrawOutputDeviceDropdown(audio);
			EndPopup();
		}

		style = oldStyle;
	}

	void DrawToolbarDivider(float lineHalfHeight = 12.0f) {
		const float prevTop = GetItemRectMin().y;
		const float prevBottom = GetItemRectMax().y;
		const float centerY = (prevTop + prevBottom) * 0.5f;

		SameLine(0, 10);
		Dummy({1.0f, prevBottom - prevTop});

		const float x = round(GetItemRectMin().x);
		GetWindowDrawList()->AddRectFilled(
			{x, round(centerY - lineHalfHeight)},
			{x + 1.0f, round(centerY + lineHalfHeight)},
			IM_COL32(48, 51, 59, 255)
		);

		SameLine(0, 10);
	}

	bool DrawComboBox(const char* id, const char* preview, float width) {
		const bool clicked = InvisibleButton(id, {width, 28.0f});
		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();
		ImDrawList* draw = GetWindowDrawList();

		draw->AddRectFilled(start, end,
							IsItemHovered() ? IM_COL32(20, 22, 29, 255) : IM_COL32(10, 11, 15, 255), 10.0f);
		draw->AddRect(start, end, IM_COL32(45, 48, 57, 255), 10.0f);

		constexpr float fontSize = 17.0f;
		const float textHeight = GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, preview).y;
		const float textY = round(start.y + (28.0f - textHeight) * 0.5f) - 1.0f;

		draw->PushClipRect(start, {end.x - 24.0f, end.y}, true);
		draw->AddText(GetFont(), fontSize, {start.x + 10.0f, textY}, IM_COL32(221, 226, 233, 255), preview);
		draw->PopClipRect();
		DrawArrow({end.x - 13.0f, start.y + 14.0f}, IM_COL32(148, 158, 174, 255), false);

		if (IsItemHovered())
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}

	template <typename T> float CalcComboWidth(span<const T> items, float minWidth = 0.0f) {
		float maxTextWidth = 0.0f;
		for (const T& item : items) {
			const float w = GetFont()->CalcTextSizeA(17.0f, FLT_MAX, 0.0f, item.label).x;
			maxTextWidth = max(maxTextWidth, w);
		}
		return max(minWidth, ceil(maxTextWidth + 38.0f));
	}

	template <typename T> void DrawSelectPopup(const char* popupId, ImVec2 anchor, float width, span<const T> items,
												int& currentIndex) {
		SetNextWindowPos(anchor);
		SetNextWindowSize({width, 0.0f});

		if (BeginPopup(popupId, ImGuiWindowFlags_NoMove)) {
			RegisterInputWindow();
			for (size_t i = 0; i < items.size(); ++i) {
				const int idx = static_cast<int>(i);
				PushID(idx);
				if (DrawMenuRow(items[i].label, "", currentIndex == idx)) {
					currentIndex = idx;
					MarkSettingsChanged();
					CloseCurrentPopup();
				}
				PopID();
			}
			EndPopup();
		}
	}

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

		string& token = state.apiTokens["deepseek"];
		static bool showKey = false;
		const bool hasKey = !token.empty();

		const ImVec2 rowPos = GetCursorScreenPos();
		const float availWidth = GetContentRegionAvail().x;
		DrawPanelText(rowPos, "API-ключ DeepSeek", 12.0f, IM_COL32(203, 213, 225, 255));

		const char* statusText = hasKey ? "Сохранён" : "Не задан";
		const ImU32 statusColor = hasKey ? IM_COL32(52, 211, 153, 255) : IM_COL32(251, 191, 36, 255);
		const float statusWidth = GetFont()->CalcTextSizeA(13.0f, FLT_MAX, 0, statusText).x;
		GetWindowDrawList()->AddText(GetFont(), 13.0f, {rowPos.x + availWidth - statusWidth, rowPos.y}, statusColor,
									statusText);
		Dummy({0.0f, 20.0f});

		const float eyeBtnWidth = 32.0f;
		const float inputWidth = availWidth - eyeBtnWidth - 6.0f;

		SetNextItemWidth(inputWidth);
		PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
		PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
		PushStyleVar(ImGuiStyleVar_FramePadding, {10.0f, 6.0f});
		PushStyleColor(ImGuiCol_FrameBg, IM_COL32(10, 11, 15, 255));
		PushStyleColor(ImGuiCol_Border, IM_COL32(45, 48, 57, 255));

		ImGuiInputTextFlags inputFlags = showKey ? ImGuiInputTextFlags_None : ImGuiInputTextFlags_Password;
		if (InputTextWithHint("##api_key", "sk-...", &token, inputFlags))
			MarkSettingsChanged();

		PopStyleColor(2);
		PopStyleVar(3);

		SameLine(0.0f, 6.0f);
		if (InvisibleButton("##toggle_key_eye", {eyeBtnWidth, 28.0f}))
			showKey = !showKey;

		const ImVec2 eyeMin = GetItemRectMin();
		const ImVec2 eyeMax = GetItemRectMax();
		GetWindowDrawList()->AddRectFilled(eyeMin, eyeMax,
											IM_COL32(255, 255, 255, IsItemHovered() ? 38 : 15), 10.0f);
		DrawEyeIcon({eyeMin.x + 10.0f, eyeMin.y + 8.0f}, IM_COL32(203, 213, 225, 255), showKey);
		if (IsItemHovered())
			SetMouseCursor(ImGuiMouseCursor_Hand);
	}

	void DrawOpacitySlider(UiState& state) {
		const ImVec2 rowPos = GetCursorScreenPos();
		const float availWidth = GetContentRegionAvail().x;
		DrawPanelText(rowPos, "Прозрачность виджетов", 12.0f, IM_COL32(148, 163, 184, 255));

		const string pctText = to_string(static_cast<int>(round(state.opacity * 100.0f))) + "%";
		const float pctWidth = GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0, pctText.c_str()).x;
		GetWindowDrawList()->AddText(GetFont(), 14.0f, {rowPos.x + availWidth - pctWidth, rowPos.y},
									IM_COL32(226, 232, 240, 255), pctText.c_str());
		Dummy({0.0f, 18.0f});

		constexpr float minOpacity = 0.35f;
		constexpr float maxOpacity = 1.0f;
		constexpr float trackHeight = 4.0f;
		constexpr float knobRadius = 6.0f;

		InvisibleButton("##opacity_slider", {availWidth, 16.0f});
		RegisterInputItem();

		if (IsItemActive()) {
			const float usableWidth = availWidth - knobRadius * 2.0f;
			const float t = clamp((GetMousePos().x - GetItemRectMin().x - knobRadius) / usableWidth, 0.0f, 1.0f);
			const float nextOpacity = round((minOpacity + t * (maxOpacity - minOpacity)) * 100.0f) / 100.0f;

			if (nextOpacity != state.opacity) {
				state.opacity = nextOpacity;
				MarkSettingsChanged();
			}
		}

		const ImVec2 start = GetItemRectMin();
		const float centerY = start.y + 8.0f;
		const float t = clamp((state.opacity - minOpacity) / (maxOpacity - minOpacity), 0.0f, 1.0f);
		const float knobX = start.x + knobRadius + t * (availWidth - knobRadius * 2.0f);

		ImDrawList* draw = GetWindowDrawList();
		const ImDrawListFlags oldFlags = draw->Flags;
		draw->Flags |= ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AntiAliasedLines;

		draw->AddRectFilled(
			{start.x, centerY - trackHeight * 0.5f},
			{start.x + availWidth, centerY + trackHeight * 0.5f},
			IM_COL32(255, 255, 255, 30),
			99.0f
		);
		draw->AddCircleFilled(
			{knobX, centerY},
			knobRadius,
			(IsItemHovered() || IsItemActive()) ? IM_COL32(255, 255, 255, 255) : IM_COL32(226, 232, 240, 255),
			16
		);

		draw->Flags = oldFlags;
		if (IsItemHovered() || IsItemActive())
			SetMouseCursor(ImGuiMouseCursor_Hand);
	}

	void DrawSettingsPopover(UiState& state, ImVec2 buttonEnd) {
		static double openedAt = 0.0;
		if (!IsPopupOpen("##settings_menu")) {
			openedAt = GetTime();
			return;
		}

		float progress = clamp(static_cast<float>((GetTime() - openedAt) / 0.16), 0.0f, 1.0f);
		const float remaining = 1.0f - progress;
		const float offsetY = 8.0f * remaining * remaining * remaining;

		constexpr float menuWidth = 340.0f;
		SetNextWindowPos({buttonEnd.x - menuWidth, buttonEnd.y + 8.0f - offsetY});
		SetNextWindowSize({menuWidth, 0.0f}, ImGuiCond_Always);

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

			// API Key
			DrawApiKeySection(state);
			Dummy({0.0f, 6.0f});

			// Модель ИИ и Перевод речи
			const float colWidth = (availWidth - 8.0f) * 0.5f;
			const ImVec2 gridStart = GetCursorScreenPos();

			DrawPanelText(gridStart, "Модель ИИ", 11.0f, IM_COL32(148, 163, 184, 255));
			SetCursorScreenPos({gridStart.x, gridStart.y + 16.0f});

			if (DrawComboBox("##model_combo", GetAiModel(state.modelIndex).label, colWidth))
				OpenPopup("##model_select");
			const ImVec2 modelAnchor = {GetItemRectMin().x, GetItemRectMax().y + 4.0f};

			DrawPanelText({gridStart.x + colWidth + 8.0f, gridStart.y}, "Перевод", 11.0f,IM_COL32(148, 163, 184, 255));
			SetCursorScreenPos({gridStart.x + colWidth + 8.0f, gridStart.y + 16.0f});

			if (DrawComboBox("##trans_combo", GetTranslationOption(state.translationIndex).label, colWidth))
				OpenPopup("##trans_select");
			const ImVec2 transAnchor = {GetItemRectMin().x, GetItemRectMax().y + 4.0f};

			DrawSelectPopup("##model_select", modelAnchor, colWidth, GetAiModels(), state.modelIndex);
			DrawSelectPopup("##trans_select", transAnchor, colWidth, GetTranslationOptions(), state.translationIndex);

			DrawSectionDivider();

			// Режим при скрытом оверлее
			DrawPanelText(GetCursorScreenPos(), "Режим при скрытом оверлее", 11.0f, IM_COL32(148, 163, 184, 255));
			Dummy({0.0f, 18.0f});

			if (DrawRadioRow("Только просмотр (клики сквозь)", state.pinnedMode == PinnedMode::ViewOnly)) {
				state.pinnedMode = PinnedMode::ViewOnly;
				MarkSettingsChanged();
			}
			if (DrawRadioRow("Полностью функциональный", state.pinnedMode == PinnedMode::Functional)) {
				state.pinnedMode = PinnedMode::Functional;
				MarkSettingsChanged();
			}

			DrawSectionDivider();

			// Прозрачность виджетов
			DrawOpacitySlider(state);
			DrawSectionDivider();

			// Версия клиента и канал обновлений
			const ImVec2 verPos = GetCursorScreenPos();
			DrawPanelText(verPos, "Версия клиента", 11.0f, IM_COL32(148, 163, 184, 255));
			const string buildLabel = string(AppConfig::kClientVersion) + " (x64 DirectX 11)";
			GetWindowDrawList()->AddText(GetFont(), 14.0f, {verPos.x, verPos.y + 15.0f},
										IM_COL32(226, 232, 240, 255), buildLabel.c_str());

			const char* checkText = state.checkingUpdates ? "Поиск..." : "Проверить";
			const float checkBtnWidth = GetFont()->CalcTextSizeA(17.0f, FLT_MAX, 0, checkText).x + 20.0f;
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

			DrawSelectPopup("##channel_select", chanAnchor, chanWidth, GetUpdateChannels(), state.updateChannel);

			EndPopup();
		}

		style = oldStyle;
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
		SetNextWindowPos({(primary.left + primary.right) * 0.5f, primary.top + 32.f},
			ImGuiCond_Always, {0.5f, 0.f});
	SetNextWindowSizeConstraints({0, 0}, {static_cast<float>(area.right - area.left), FLT_MAX});

	ImGuiStyle& style = GetStyle();
	const ImGuiStyle oldStyle = style;

	style.WindowPadding = {14, 8};
	style.WindowRounding = 16;
	style.WindowBorderSize = 1;
	style.Colors[ImGuiCol_WindowBg] = ColorConvertU32ToFloat4(IM_COL32(18, 20, 27, 255));
	style.Colors[ImGuiCol_Border] = ColorConvertU32ToFloat4(IM_COL32(24, 25, 29, 255));

	Begin("Main", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
		ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
		ImGuiWindowFlags_HorizontalScrollbar);
	style = oldStyle;

	if (manuallyPositioned && !IsMouseDown(ImGuiMouseButton_Left)) {
		const ImVec2 pos = GetWindowPos();
		const float left = static_cast<float>(area.left);
		const float maxX = max(left, area.right - GetWindowWidth());
		SetWindowPos({clamp(pos.x, left, maxX), pos.y});
	}
	RegisterInputWindow();

	if (state.showMain) {
		const float rowTop = GetCursorPosY();

		DragHandleIcon("##window_drag_handle", 32, manuallyPositioned);
		SameLine(0, 0);
		DrawAppDropdown(state.audio);

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1);
		if (DrawToolbarButton("Выделить", ToolbarIcon::SelectText))
			state.capturingRegion = true;
		
		SameLine(0, 8);
		if (DrawToolbarButton("Транскрипт", ToolbarIcon::Transcript,
							state.showTranscript ? ToolbarStyle::Active : ToolbarStyle::Normal)) {
			state.showTranscript = !state.showTranscript;
			MarkSettingsChanged();
		}

		SameLine(0, 8);
		if (DrawToolbarButton("Ответы ИИ", ToolbarIcon::Answers,
							state.showAnswers ? ToolbarStyle::Active : ToolbarStyle::Normal)) {
			state.showAnswers = !state.showAnswers;
			MarkSettingsChanged();
		}

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1);
		DrawPromptMenu(state);

		SameLine(0, 8);
		DrawUpdatesMenu(state);

		SameLine(0, 8);
		const bool hasApiKey = state.modelIndex == 0 || !state.apiTokens["deepseek"].empty();
		const ToolbarMark settingsMark = hasApiKey ? ToolbarMark::BlueDot : ToolbarMark::YellowDot;
		if (DrawToolbarButton("Настройки", ToolbarIcon::Settings, ToolbarStyle::Normal, settingsMark))
			OpenPopup("##settings_menu");

		DrawSettingsPopover(state, GetItemRectMax());

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1);
		if (DrawToolbarButton("Скрыть", ToolbarIcon::Hide, ToolbarStyle::Light)) {
			state.showMain = !state.showMain;
			MarkSettingsChanged();
		}
	} else {
		DragHandleIcon("##window_drag_handle", 20, manuallyPositioned);
		SameLine(0, 0);

		DrawCompactAudioSource(state.audio);
		DrawToolbarDivider(8.0f);

		if (DrawToolbarButton("Открыть оверлей", ToolbarIcon::None, ToolbarStyle::Gray, ToolbarMark::None)) {
			state.showMain = !state.showMain;
			MarkSettingsChanged();
		}
	}

	End();
}
