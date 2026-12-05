#include "ui/panels/AudioSourceMenu.h"
#include "core/Log.h"
#include "core/AudioCapture.h"
#include "ui/Widgets.h"
#include "ui/panels/PanelControls.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>


namespace {
	using namespace ImGui;
	using std::vector, std::string, std::optional, std::string_view, std::clamp, std::min, std::to_string;
	using PanelControls::DrawMenuCaption, PanelControls::DrawMenuRow, PanelControls::DrawPanelText;

	vector<AudioSource> gApplications;
	vector<AudioSource> gOutputDevices;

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

			drawing->AddRectFilled({x, bottom - height}, {x + 2.0f, bottom}, IM_COL32(52, 211, 153, 255), 1.0f);
		}
	}

	void DrawOutputDeviceDropdown(AudioState& audio) {
		auto& selectedSource = audio.selectedSource;
		static bool listOpen = false;

		if (IsWindowAppearing())
			listOpen = false;

		DrawMenuCaption("Выбор устройства вывода (Loopback)");
		if (InvisibleButton("##output_device", {GetContentRegionAvail().x, 30.0f}))
			listOpen = !listOpen;

		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();
		ImDrawList* drawing = GetWindowDrawList();
		const bool hovered = IsItemHovered();

		drawing->AddRectFilled(start, end, hovered ? IM_COL32(20, 22, 29, 255) : IM_COL32(10, 11, 15, 255), 10.0f);
		drawing->AddRect(start, end, listOpen ? IM_COL32(51, 90, 77, 255) : IM_COL32(45, 48, 57, 255), 10.0f);

		const char* label = (selectedSource && selectedSource->type == AudioSourceType::OutputDevice)
								? selectedSource->name.c_str()
								: "Устройство вывода...";

		drawing->PushClipRect(start, {end.x - 28.0f, end.y}, true);
		DrawPanelText({start.x + 12.0f, start.y + 8.0f}, label, 12.0f, IM_COL32(221, 226, 234, 255));

		drawing->PopClipRect();
		DrawArrow({end.x - 15.0f, start.y + 15.0f}, IM_COL32(148, 158, 174, 255), listOpen);

		if (!listOpen)
			return;

		if (gOutputDevices.empty()) {
			TextDisabled("Нет устройств вывода");
			return;
		}

		const int rows = min<int>(4, static_cast<int>(gOutputDevices.size()));
		const float height = rows * 32.0f + (rows - 1) * GetStyle().ItemSpacing.y;
		if (BeginChild("##output_device_list", {0.0f, height})) {
			for (const AudioSource& device : gOutputDevices) {
				const bool selected = selectedSource && selectedSource->type == AudioSourceType::OutputDevice &&
					selectedSource->deviceId == device.deviceId;

				PushID(&device);
				const bool clicked = DrawMenuRow(device.name.c_str(), "", selected);
				PopID();

				if (clicked) {
					selectedSource = device;
					AudioCapture::Start(device);
					LogInfo("AudioUI", "Выбрано устройство вывода: " + device.name);
					listOpen = false;
					CloseCurrentPopup();
					break;
				}
			}
		}
		EndChild();
	}
}

void DrawCompactAudioSource(const AudioState& audio) {
	const string buttonText = FormatSourceLabel(audio.selectedSource);
	constexpr float kTextSize = 16.5f;
	constexpr float kHeight = 20.0f;

	ImFont* font = GetFont();
	const ImVec2 textDim = font->CalcTextSizeA(kTextSize, 10000.0f, 0.0f, buttonText.c_str());
	constexpr float kWaveWidth = 10.0f;
	constexpr float kGap = 8.0f;
	const float width = round(kWaveWidth + kGap + textDim.x);

	Dummy({width, kHeight});

	const ImVec2 start = GetItemRectMin();
	const float centerY = start.y + kHeight * 0.5f;
	DrawAudioWave(start, centerY);

	const float textX = round(start.x + kWaveWidth + kGap);
	const float textY = round(centerY - textDim.y * 0.5f) - 1.0f;
	GetWindowDrawList()->AddText(font, kTextSize, {textX, textY}, IM_COL32(221, 226, 233, 255), buttonText.c_str());
}

void DrawAudioSourceDropdown(AudioState& audio) {
	auto& selectedSource = audio.selectedSource;
	static double menuOpenedAt = 0.0;

	const string buttonText = FormatSourceLabel(selectedSource);
	constexpr float kTextSize = 17.0f;
	const float textWidth = GetFont()->CalcTextSizeA(kTextSize, 10000.0f, 0.0f, buttonText.c_str()).x;

	if (InvisibleButton("##application_button", {30.0f + textWidth + 28.0f, 32.0f})) {
		gApplications = GetRunningApplications();
		gOutputDevices = GetOutputDevices();
		menuOpenedAt = GetTime();
		OpenPopup("##application_menu");
	}

	const ImVec2 start = GetItemRectMin();
	const ImVec2 end = GetItemRectMax();
	const bool hovered = IsItemHovered();
	ImDrawList* drawing = GetWindowDrawList();

	drawing->AddRectFilled(start, end, hovered ? IM_COL32(20, 48, 42, 255) : IM_COL32(17, 36, 37, 255), 12.0f);
	drawing->AddRect(start, end, IM_COL32(53, 91, 82, 255), 12.0f);

	DrawAudioWave({start.x + 12.0f, start.y}, start.y + 16.0f);

	drawing->AddText(GetFont(), kTextSize,
					{start.x + 30.0f, start.y + (32.0f - kTextSize) * 0.5f},
					IM_COL32(209, 250, 229, 255), buttonText.c_str());

	const bool menuOpen = IsPopupOpen("##application_menu");
	DrawArrow({end.x - 17.0f, start.y + 16.0f}, IM_COL32(110, 220, 183, 255), menuOpen);

	if (!menuOpen)
		return;

	const float progress = clamp(static_cast<float>((GetTime() - menuOpenedAt) / 0.16), 0.0f, 1.0f);
	const float remaining = 1.0f - progress;
	const float offsetY = 8.0f * remaining * remaining * remaining;

	SetNextWindowPos({start.x, end.y + 8.0f - offsetY});
	SetNextWindowSize({258.0f, 0.0f}, ImGuiCond_Always);

	ImGuiStyle& style = GetStyle();
	const ImGuiStyle oldStyle = style;

	style.PopupRounding = 15.0f;
	style.PopupBorderSize = 1.0f;
	style.WindowPadding = {11.0f, 10.0f};
	style.ItemSpacing = {0.0f, 4.0f};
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

		const int visibleRows = clamp(static_cast<int>(gApplications.size()), 1, 4);
		const float listHeight = visibleRows * 32.0f + (visibleRows - 1) * listStyle.ItemSpacing.y;

		bool applicationChosen = false;
		if (BeginChild("##application_list", {0.0f, listHeight})) {
			if (gApplications.empty())
				TextDisabled("Пока нет приложений со звуком");

			for (const AudioSource& app : gApplications) {
				const bool selected = selectedSource && selectedSource->type == AudioSourceType::Application &&
					selectedSource->processId == app.processId;
				const string detail = selected ? "Выбрано" : "PID " + to_string(app.processId);

				PushID(static_cast<int>(app.processId));
				const bool clicked = DrawMenuRow(app.name.c_str(), detail.c_str(), selected);
				PopID();

				if (clicked) {
					selectedSource = app;
					AudioCapture::Start(app);
					LogInfo("AudioUI", "Выбрано приложение: " + app.name);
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
