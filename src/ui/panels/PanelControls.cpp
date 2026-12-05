#include "ui/panels/PanelControls.h"
#include <cfloat>

namespace PanelControls {
	void DrawSectionDivider() {
		Dummy({0.0f, 6.0f});
		const ImVec2 pos = GetCursorScreenPos();
		GetWindowDrawList()->AddLine(pos, {pos.x + GetContentRegionAvail().x, pos.y}, IM_COL32(34, 36, 43, 255));
		Dummy({0.0f, 6.0f});
	}

	void DrawPanelText(ImVec2 position, const char* text, float size, ImU32 color) {
		const float fontSize = (size >= 12.0f) ? 17.0f : 14.0f;
		position.y -= (fontSize - size) * 0.5f;
		GetWindowDrawList()->AddText(GetFont(), fontSize, position, color, text);
	}

	void DrawMenuCaption(const char* text) {
		const ImVec2 start = GetCursorScreenPos();
		DrawPanelText({start.x + 8.0f, start.y + 2.0f}, text, 11.0f, IM_COL32(148, 163, 184, 255));
		Dummy({0.0f, 16.0f});
	}

	bool DrawMenuRow(const char* name, const char* detail, bool selected) {
		const bool clicked = InvisibleButton(name, {GetContentRegionAvail().x, 32.0f});
		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();

		if (selected || IsItemHovered()) {
			const ImU32 background = selected ? IM_COL32(39, 41, 48, 255) : IM_COL32(31, 33, 40, 255);
			GetWindowDrawList()->AddRectFilled(start, end, background, 10.0f);
		}

		ImDrawList* drawing = GetWindowDrawList();
		constexpr float kDetailSize = 14.0f;
		const auto detailLabel = FitLabel(detail, GetFont(), kDetailSize, (end.x - start.x) * 0.4f);
		const float detailWidth = GetFont()->CalcTextSizeA(kDetailSize, FLT_MAX, 0.0f, detailLabel.c_str()).x;
		const float detailX = end.x - 10.0f - detailWidth;
		const float nameRight = detail[0] ? detailX - 8.0f : end.x - 10.0f;

		const auto nameLabel = FitLabel(name, GetFont(), 17.0f, nameRight - start.x - 10.0f);
		drawing->PushClipRect(start, {nameRight, end.y}, true);
		DrawPanelText({start.x + 10.0f, start.y + 9.0f}, nameLabel.c_str(), 13.0f,
					selected ? IM_COL32(241, 245, 249, 255) : IM_COL32(203, 213, 225, 255));
		drawing->PopClipRect();

		drawing->AddText(GetFont(), kDetailSize, {detailX, start.y + 9.0f},
						selected ? IM_COL32(52, 211, 153, 255) : IM_COL32(148, 163, 184, 255), detailLabel.c_str());
		
		if ((nameLabel != name || detailLabel != detail) && IsItemHovered())
			SetTooltip("%s %s", name, detail);

		return clicked;
	}

	bool DrawComboBox(const char* id, const char* preview, float width) {
		const bool clicked = InvisibleButton(id, {width, 28.0f});
		const ImVec2 start = GetItemRectMin();
		const ImVec2 end = GetItemRectMax();
		ImDrawList* draw = GetWindowDrawList();

		draw->AddRectFilled(start, end, IsItemHovered() ? IM_COL32(20, 22, 29, 255) : IM_COL32(10, 11, 15, 255), 10.0f);
		draw->AddRect(start, end, IM_COL32(45, 48, 57, 255), 10.0f);

		constexpr float kFontSize = 17.0f;
		const float textHeight = GetFont()->CalcTextSizeA(kFontSize, FLT_MAX, 0.0f, preview).y;
		const float textY = round(start.y + (28.0f - textHeight) * 0.5f) - 1.0f;

		const auto label = FitLabel(preview, GetFont(), kFontSize, width - 34.0f);
		if (label != preview && IsItemHovered())
			SetTooltip("%s", preview);

		draw->PushClipRect(start, {end.x - 24.0f, end.y}, true);
		draw->AddText(GetFont(), kFontSize, {start.x + 10.0f, textY}, IM_COL32(221, 226, 233, 255), label.c_str());
		draw->PopClipRect();
		DrawArrow({end.x - 13.0f, start.y + 14.0f}, IM_COL32(148, 158, 174, 255), false);

		if (IsItemHovered())
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}
}
