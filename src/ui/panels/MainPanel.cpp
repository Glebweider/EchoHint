#include "core/AudioSources.h"
#include "core/Settings.h"
#include "imgui.h"
#include "ui/MonitorArea.h"
#include "ui/OverlayUI.h"
#include "ui/Widgets.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace ImGui;
using namespace std;

namespace {
	vector<AudioSource> applications;
	vector<AudioSource> outputDevices;

	void DragHandleIcon(const char* id, float size) {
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
		while (endByte < sourceName.size() && letters < 16) {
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
}

void DrawMainPanel(UiState& state) {
	SetNextWindowPos({GetMainViewport()->GetCenter().x, 32.f}, ImGuiCond_Appearing, ImVec2(0.5f, 0.f));
	SetNextWindowSize({0.0f, 0.0f});
	SetNextWindowSizeConstraints({0.0f, 0.0f}, {1226.0f, FLT_MAX});

	ImGuiStyle& style = GetStyle();
	const ImGuiStyle oldStyle = style;

	style.WindowPadding = {14, 8};
	style.WindowRounding = 16;
	style.WindowBorderSize = 1;
	style.Colors[ImGuiCol_WindowBg] = ColorConvertU32ToFloat4(IM_COL32(18, 20, 27, 255));
	style.Colors[ImGuiCol_Border] = ColorConvertU32ToFloat4(IM_COL32(24, 25, 29, 255));

	Begin("Main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
	style = oldStyle;
	RegisterInputWindow();

	if (state.showMain) {
		const float rowTop = GetCursorPosY();

		DragHandleIcon("##window_drag_handle", 32);
		SameLine(0, 0);
		DrawAppDropdown(state.audio);

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1);
		DrawToolbarButton("Выделить", ToolbarIcon::SelectText);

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
		DrawToolbarButton("Тех. ассистент", ToolbarIcon::Document,
						ToolbarStyle::Normal, ToolbarMark::Arrow);

		SameLine(0, 8);
		DrawToolbarButton("Обновить v2.5.0", ToolbarIcon::Download,
						ToolbarStyle::Update, ToolbarMark::BlueDot);

		SameLine(0, 8);
		DrawToolbarButton("Настройки", ToolbarIcon::Settings,
						ToolbarStyle::Normal, ToolbarMark::YellowDot);

		DrawToolbarDivider();
		SetCursorPosY(rowTop + 1);
		if (DrawToolbarButton("Скрыть", ToolbarIcon::Hide, ToolbarStyle::Light)) {
			state.showMain = !state.showMain;
			MarkSettingsChanged();
		}
	} else {
		DragHandleIcon("##window_drag_handle", 20);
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
