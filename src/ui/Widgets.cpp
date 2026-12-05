#include "ui/Widgets.h"
#include <cmath>
#include <cstring>

using namespace ImGui;
using namespace std;

string FitLabel(const char* value, ImFont* font, float size, float width) {
	if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, value).x <= width)
		return value;

	constexpr char kEllipsis[] = "…";
	const float remaining = width - font->CalcTextSizeA(size, FLT_MAX, 0.0f, kEllipsis).x;
	if (remaining < 0.0f)
		return {};

	const char* end = value;
	font->CalcTextSizeA(size, remaining, 0.0f, value, nullptr, &end);
	return string(value, end) + kEllipsis;
}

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

void DrawToolbarIcon(ToolbarIcon icon, ImVec2 start, ImU32 color) {
	ImDrawList* drawing = GetWindowDrawList();
	auto point = [start](float x, float y) { return ImVec2(start.x + x, start.y + y); };
	auto line = [&](float x1, float y1, float x2, float y2) {
		drawing->AddLine(point(x1, y1), point(x2, y2), color, 1.2f);
	};

	switch (icon) {
		case ToolbarIcon::SelectText: line(1, 4, 1, 1);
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
		case ToolbarIcon::Answers: line(7, 0.5f, 1.5f, 7);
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
		case ToolbarIcon::None: break;
	}
}

bool DrawToolbarButton(const char* label, ToolbarIcon icon, ToolbarStyle style, ToolbarMark mark) {
	const float height = (style != ToolbarStyle::Gray) ? 30.0f : 20.0f;
	constexpr float kPadding = 12.0f;
	const float iconSize = (icon != ToolbarIcon::None) ? 12.0f : 0.0f;
	const float gap = (icon != ToolbarIcon::None) ? 7.0f : 0.0f;
	constexpr float kFontSize = 16.5f;

	ImFont* font = GetFont();
	const ImVec2 textSize = font->CalcTextSizeA(kFontSize, 10000.0f, 0.0f, label);
	const float markGap = (mark == ToolbarMark::None) ? 0.0f : 6.0f;
	const float markWidth = (mark == ToolbarMark::None) ? 0.0f : 8.0f;
	const float width = round(kPadding + iconSize + gap + textSize.x + markGap + markWidth + kPadding);

	const bool clicked = InvisibleButton(label, {width, height});
	RegisterInputItem();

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
		case ToolbarStyle::Gray: background = IM_COL32(255, 255, 255, 38);
			hoverColor = IM_COL32(255, 255, 255, 64);
			border = IM_COL32(0, 0, 0, 0);
			textColor = IM_COL32(255, 255, 255, 255);
			break;
	}

	ImDrawList* drawing = GetWindowDrawList();
	const ImDrawListFlags savedFlags = drawing->Flags;
	drawing->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;

	drawing->AddRectFilled(start, end, hovered ? hoverColor : background, 11.0f);
	if ((border >> 24) != 0)
		drawing->AddRect(start, end, border, 11.0f);

	const float iconX = round(start.x + kPadding);
	const float iconY = round(centerY - iconSize * 0.5f);
	DrawToolbarIcon(icon, {iconX, iconY}, textColor);

	const float textX = round(start.x + kPadding + iconSize + gap);
	const float textY = round(centerY - textSize.y * 0.5f) - 1.0f;
	drawing->AddText(font, kFontSize, {textX, textY}, textColor, label);

	const ImVec2 markCenter = {round(end.x - kPadding - markWidth * 0.5f), round(centerY)};
	if (mark == ToolbarMark::Arrow) {
		DrawArrow(markCenter, textColor, false);
	} else if (mark == ToolbarMark::BlueDot || mark == ToolbarMark::YellowDot) {
		const ImU32 dotColor = (mark == ToolbarMark::BlueDot)
									? IM_COL32(43, 135, 171, 255)
									: IM_COL32(250, 194, 38, 255);
		drawing->AddCircleFilled(markCenter, 3.0f, dotColor);
	}

	drawing->Flags = savedFlags;
	if (hovered)
		SetMouseCursor(ImGuiMouseCursor_Hand);

	return clicked;
}

vector<ImRect>& OverlayInputRects() {
	static vector<ImRect> rects;
	return rects;
}

void RegisterInputItem() {
	ImRect rect(GetItemRectMin(), GetItemRectMax());
	rect.ClipWith(GetCurrentWindow()->ClipRect);
	if (rect.GetWidth() > 0 && rect.GetHeight() > 0)
		OverlayInputRects().push_back(rect);
}

void RegisterInputWindow() {
	OverlayInputRects().push_back(GetCurrentWindow()->OuterRectClipped);
}

void DrawMessage(const char* id, const char* text) {
	const float width = ImMax(1.0f, GetContentRegionAvail().x);
	const ImVec2 size = CalcTextSize(text, nullptr, false, width);

	PushStyleVar(ImGuiStyleVar_FramePadding, {0, 0});
	PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
	PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
	InputTextMultiline(id, const_cast<char*>(text), strlen(text) + 1,
						{ImMin(width, size.x + 1), size.y + 1},
						ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
	PopStyleColor();
	PopStyleVar(2);

	RegisterInputItem();
}
