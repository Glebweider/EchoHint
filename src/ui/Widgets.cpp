#include "Widgets.h"
#include <imgui_internal.h>

using namespace ImGui;


void DrawArrow(ImVec2 center, ImU32 color, bool open) {
	ImDrawList* drawing = GetWindowDrawList();
	const float tip = open ? -2.0f : 2.0f;

	const ImDrawListFlags oldFlags = drawing->Flags;
	drawing->Flags |= ImDrawListFlags_AntiAliasedLines;

	drawing->PathLineTo({center.x - 3.5f, center.y - tip});
	drawing->PathLineTo({center.x, center.y + tip});
	drawing->PathLineTo({center.x + 3.5f, center.y - tip});
	drawing->PathStroke(color, 0, 1.0f);

	drawing->Flags = oldFlags;
}

static void DrawToolbarIcon(ToolbarIcon icon, ImVec2 start, ImU32 color) {
	ImDrawList* drawing = GetWindowDrawList();

	auto point = [start](float x, float y) {
		return ImVec2(start.x + x, start.y + y);
	};

	auto line = [&](float x1, float y1, float x2, float y2) {
		drawing->AddLine(point(x1, y1), point(x2, y2), color, 1.2f);
	};

	switch (icon) {
		case ToolbarIcon::SelectText:
			// Четыре уголка рамки выделения.
			line(1, 4, 1, 1);
			line(1, 1, 4, 1);
			line(8, 1, 11, 1);
			line(11, 1, 11, 4);
			line(11, 8, 11, 11);
			line(11, 11, 8, 11);
			line(4, 11, 1, 11);
			line(1, 11, 1, 8);
			break;

		case ToolbarIcon::Transcript: drawing->AddRect(point(0.5f, 1), point(11.5f, 8.5f), color, 2);
			line(3, 8.5f, 3, 11);
			line(3, 11, 6, 8.5f);
			line(3, 4, 8, 4);
			break;

		case ToolbarIcon::Answers:
			// Молния.
			line(7, 0.5f, 1.5f, 7);
			line(1.5f, 7, 5.5f, 7);
			line(5.5f, 7, 4.5f, 11.5f);
			line(4.5f, 11.5f, 11, 4.5f);
			line(11, 4.5f, 6.5f, 4.5f);
			line(6.5f, 4.5f, 7, 0.5f);
			break;

		case ToolbarIcon::Document: line(2, 1, 7, 1);
			line(7, 1, 10, 4);
			line(10, 4, 10, 11);
			line(10, 11, 2, 11);
			line(2, 11, 2, 1);
			line(7, 1, 7, 4);
			line(7, 4, 10, 4);
			line(4, 7, 8, 7);
			break;

		case ToolbarIcon::Download: line(6, 1, 6, 7);
			line(3, 4.5f, 6, 7.5f);
			line(6, 7.5f, 9, 4.5f);
			line(1, 8, 1, 10.5f);
			line(1, 10.5f, 11, 10.5f);
			line(11, 10.5f, 11, 8);
			break;

		case ToolbarIcon::Settings: drawing->AddCircle(point(6, 6), 3.8f, color, 12, 1.2f);
			drawing->AddCircle(point(6, 6), 1.3f, color, 10);
			line(6, 0, 6, 2);
			line(6, 10, 6, 12);
			line(0, 6, 2, 6);
			line(10, 6, 12, 6);
			line(2, 2, 3.3f, 3.3f);
			line(8.7f, 8.7f, 10, 10);
			line(2, 10, 3.3f, 8.7f);
			line(8.7f, 3.3f, 10, 2);
			break;

		case ToolbarIcon::Hide: line(0.5f, 6, 3, 3.5f);
			line(3, 3.5f, 6, 2.5f);
			line(6, 2.5f, 9, 3.5f);
			line(9, 3.5f, 11.5f, 6);
			line(11.5f, 6, 9, 8.5f);
			line(9, 8.5f, 6, 9.5f);
			line(6, 9.5f, 3, 8.5f);
			line(3, 8.5f, 0.5f, 6);
			line(1, 1, 11, 11);
			break;
	}
}

bool DrawToolbarButton(const char* label, ToolbarIcon icon, ToolbarStyle style, ToolbarMark mark) {
	constexpr float height = 30.0f;
	constexpr float padding = 12.0f;
	constexpr float iconSize = 12.0f;
	constexpr float gap = 7.0f;
	constexpr float fontSize = 16.5f; // Размер текста всех кнопок меняется здесь.

	ImFont* font = GetFont();
	const float textWidth = font->CalcTextSizeA(fontSize, 10000.0f, 0, label).x;
	const float markWidth = mark == ToolbarMark::None ? 0.0f : 14.0f;
	const float width = padding + iconSize + gap + textWidth + markWidth + padding;

	const bool clicked = InvisibleButton(label, {width, height});
	const bool hovered = IsItemHovered();
	const ImVec2 start = GetItemRectMin();
	const ImVec2 end = GetItemRectMax();
	const float centerY = start.y + height * 0.5f;

	ImU32 background = IM_COL32(27, 29, 36, 255);
	ImU32 hoverColor = IM_COL32(38, 41, 49, 255);
	ImU32 border = IM_COL32(50, 53, 62, 255);
	ImU32 textColor = IM_COL32(221, 226, 233, 255);

	switch (style) {
		case ToolbarStyle::Normal: break;
		case ToolbarStyle::Active: background = IM_COL32(39, 42, 49, 255);
			hoverColor = IM_COL32(47, 51, 59, 255);
			border = IM_COL32(72, 76, 85, 255);
			break;
		case ToolbarStyle::Update: background = IM_COL32(16, 41, 55, 255);
			hoverColor = IM_COL32(20, 52, 68, 255);
			border = IM_COL32(19, 91, 118, 255);
			textColor = IM_COL32(173, 224, 244, 255);
			break;
		case ToolbarStyle::Light: background = IM_COL32(241, 245, 249, 255);
			hoverColor = IM_COL32(223, 229, 237, 255);
			border = IM_COL32(235, 239, 245, 255);
			textColor = IM_COL32(20, 25, 36, 255);
			break;
	}

	ImDrawList* drawing = GetWindowDrawList();

	const ImDrawListFlags savedFlags = drawing->Flags;
	drawing->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;

	drawing->AddRectFilled(start, end, hovered ? hoverColor : background, 11.0f);
	drawing->AddRect(start, end, border, 11.0f);

	DrawToolbarIcon(icon, {start.x + padding, centerY - iconSize * 0.5f}, textColor);

	const float textX = start.x + padding + iconSize + gap;
	drawing->AddText(font, fontSize, {textX, centerY - fontSize * 0.5f}, textColor, label);

	const ImVec2 markCenter = {end.x - padding - 3, centerY};

	if (mark == ToolbarMark::Arrow) {
		drawing->PathLineTo({markCenter.x - 3.5f, centerY - 1.5f});
		drawing->PathLineTo({markCenter.x, centerY + 2.0f});
		drawing->PathLineTo({markCenter.x + 3.5f, centerY - 1.5f});
		drawing->PathStroke(textColor, 0, 1.0f);
	} else if (mark == ToolbarMark::BlueDot || mark == ToolbarMark::YellowDot) {
		const ImU32 dotColor = mark == ToolbarMark::BlueDot
									? IM_COL32(43, 135, 171, 255)
									: IM_COL32(250, 194, 38, 255);
		drawing->AddCircleFilled(markCenter, 3.0f, dotColor);
	}

	drawing->Flags = savedFlags;

	if (hovered) SetMouseCursor(ImGuiMouseCursor_Hand);
	return clicked;
}
