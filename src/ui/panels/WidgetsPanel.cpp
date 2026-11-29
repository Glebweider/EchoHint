#include "WidgetPanel.h"
#include "ui/Widgets.h"
#include "imgui_internal.h"
#include <cfloat>

using namespace ImGui;


namespace WidgetPanel {
	namespace {
		constexpr ImU32 kPanelBg = IM_COL32(18, 20, 28, 255);
		constexpr ImU32 kPanelBorder = IM_COL32(255, 255, 255, 20);
		constexpr ImU32 kHeaderBg = IM_COL32(255, 255, 255, 5);
		constexpr ImU32 kHeaderLine = IM_COL32(255, 255, 255, 18);
		constexpr ImU32 kBadgeBg = IM_COL32(255, 255, 255, 15);
		constexpr ImU32 kBadgeText = IM_COL32(203, 213, 225, 255);
		constexpr ImU32 kBtnHoverBg = IM_COL32(255, 255, 255, 26);
		constexpr ImU32 kScrollbarGrab = IM_COL32(255, 255, 255, 36);
		constexpr ImU32 kScrollbarGrabHover = IM_COL32(255, 255, 255, 71);
		constexpr ImU32 kResizeGripIdle = IM_COL32(148, 163, 184, 102);

		constexpr float kPanelRounding = 16.0f;
		constexpr float kHeaderHeight = 36.0f;
		constexpr float kHeaderItemHeight = 20.0f;
		constexpr float kHeaderItemOffsetY = 8.0f;
		constexpr float kBodyPadding = 14.0f;
		constexpr float kResizeHandleSize = 16.0f;

		void DrawResizeHandle(ImGuiWindow* window) {
			if (window->SkipItems || (window->Flags & ImGuiWindowFlags_NoResize))
				return;

			const ImVec2 maxPos = window->Rect().Max;
			const ImRect handle({maxPos.x - kResizeHandleSize, maxPos.y - kResizeHandleSize}, maxPos);
			OverlayInputRects().push_back(handle);

			const ImU32 color = handle.Contains(GetMousePos()) ? muted : kResizeGripIdle;
			GetWindowDrawList()->AddTriangleFilled(
				{maxPos.x - 5.0f, maxPos.y - 13.0f},
				{maxPos.x - 5.0f, maxPos.y - 5.0f},
				{maxPos.x - 13.0f, maxPos.y - 5.0f},
				color
			);
		}

		void HandleHeaderDrag(ImGuiWindow* window, ImVec2 pos, float dragWidth) {
			if (window->Flags & ImGuiWindowFlags_NoMove)
				return;

			SetCursorScreenPos(pos);
			InvisibleButton("##drag", {dragWidth, kHeaderHeight});
			RegisterInputItem();

			if (IsItemHovered() || IsItemActive())
				SetMouseCursor(ImGuiMouseCursor_ResizeAll);
			if (IsItemActive() && IsMouseDragging(ImGuiMouseButton_Left))
				StartMouseMovingWindow(window);
		}
	}

	void LoadFonts(const std::filesystem::path& directory) {
		ImFontAtlas* atlas = GetIO().Fonts;
		boldFont = atlas->Fonts[0];
		regularFont = atlas->AddFontFromFileTTF((directory / "segoeui.ttf").string().c_str(), 12.0f);
		monoFont = atlas->AddFontFromFileTTF((directory / "consola.ttf").string().c_str(), 11.0f);
	}

	bool BeginWidgetPanel(const char* name, ImVec2 pos, ImVec2 pivot, ImVec2 size, bool layoutUnlocked) {
		SetNextWindowPos(pos, ImGuiCond_Once, pivot);
		SetNextWindowSize(size, ImGuiCond_Once);
		SetNextWindowSizeConstraints({240.0f, 140.0f}, {FLT_MAX, FLT_MAX});

		PushFont(regularFont, 18.0f);

		PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
		PushStyleVar(ImGuiStyleVar_WindowRounding, kPanelRounding);
		PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
		PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f);
		PushStyleVar(ImGuiStyleVar_ScrollbarSize, 4.0f);

		PushStyleColor(ImGuiCol_WindowBg, kPanelBg);
		PushStyleColor(ImGuiCol_Border, kPanelBorder);
		PushStyleColor(ImGuiCol_Text, text);
		PushStyleColor(ImGuiCol_ScrollbarBg, 0u);
		PushStyleColor(ImGuiCol_ScrollbarGrab, kScrollbarGrab);
		PushStyleColor(ImGuiCol_ScrollbarGrabHovered, kScrollbarGrabHover);
		PushStyleColor(ImGuiCol_ResizeGrip, 0u);
		PushStyleColor(ImGuiCol_ResizeGripHovered, 0u);
		PushStyleColor(ImGuiCol_ResizeGripActive, 0u);

		bool& resizeFromEdges = GetIO().ConfigWindowsResizeFromEdges;
		const bool prevResizeFromEdges = resizeFromEdges;
		resizeFromEdges = false;

		ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar
			| ImGuiWindowFlags_NoCollapse
			| ImGuiWindowFlags_NoScrollbar
			| ImGuiWindowFlags_NoDocking;

		if (!layoutUnlocked)
			flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;

		const bool visible = Begin(name, nullptr, flags);
		resizeFromEdges = prevResizeFromEdges;

		return visible;
	}

	void EndWidgetPanel() {
		DrawResizeHandle(GetCurrentWindow());

		End();
		PopStyleColor(9);
		PopStyleVar(5);
		PopFont();
	}

	float Width(const char* value, ImFont* font, float size) {
		return font->CalcTextSizeA(size, FLT_MAX, 0.0f, value).x;
	}

	ImRect VisibleTextBounds(const char* value, ImFont* font, float size) {
		ImFontBaked* baked = font->GetFontBaked(size);
		ImRect bounds(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
		float pen = 0.0f;

		while (*value) {
			unsigned int codepoint = 0;
			value += ImTextCharFromUtf8(&codepoint, value, nullptr);
			const ImFontGlyph* glyph = baked->FindGlyph(static_cast<ImWchar>(codepoint));

			if (glyph) {
				if (glyph->Visible) {
					bounds.Add(ImVec2(pen + glyph->X0, glyph->Y0));
					bounds.Add(ImVec2(pen + glyph->X1, glyph->Y1));
				}
				pen += glyph->AdvanceX;
			}
		}

		return bounds.IsInverted() ? ImRect(0.0f, 0.0f, pen, size) : bounds;
	}

	void Label(ImVec2 row, float height, const char* value, ImFont* font, float size, ImU32 color,
				float centeredWidth) {
		const ImVec2 center = VisibleTextBounds(value, font, size).GetCenter();
		row.y = IM_ROUND(row.y + height * 0.5f - center.y);

		if (centeredWidth > 0.0f)
			row.x = IM_ROUND(row.x + centeredWidth * 0.5f - center.x);

		GetWindowDrawList()->AddText(font, size, row, color, value);
	}

	void Badge(ImVec2 pos, const char* value) {
		const float badgeWidth = Width(value, monoFont, 14.0f) + 12.0f;
		GetWindowDrawList()->AddRectFilled(pos, {pos.x + badgeWidth, pos.y + kHeaderItemHeight}, kBadgeBg, 4.0f);
		Label({pos.x + 6.0f, pos.y}, kHeaderItemHeight, value, monoFont, 14.0f, kBadgeText);
	}

	bool HeaderButton(const char* label, ImVec2 pos, float width, float size) {
		SetCursorScreenPos(pos);
		const bool clicked = InvisibleButton(label, {width, kHeaderItemHeight});
		RegisterInputItem();

		const bool hovered = IsItemHovered();
		if (hovered) {
			SetMouseCursor(ImGuiMouseCursor_Hand);
			GetWindowDrawList()->AddRectFilled(pos, {pos.x + width, pos.y + kHeaderItemHeight}, kBtnHoverBg, 4.0f);
		}

		Label(pos, kHeaderItemHeight, label, regularFont, size, hovered ? light : muted, width);
		return clicked;
	}

	bool Header(const char* title, const char* badge, bool& open, bool transcript) {
		const ImVec2 pos = GetWindowPos();
		const float right = pos.x + GetWindowWidth();
		ImDrawList* drawList = GetWindowDrawList();

		drawList->AddRectFilled(pos, {right, pos.y + kHeaderHeight}, kHeaderBg, kPanelRounding,
								ImDrawFlags_RoundCornersTop);
		drawList->AddLine({pos.x, pos.y + kHeaderHeight - 1.0f}, {right, pos.y + kHeaderHeight - 1.0f}, kHeaderLine);

		const float hideX = right - 34.0f;
		const float clearWidth = Width("Очистить", regularFont, 15.0f) + 12.0f;
		const float actionsX = transcript ? (hideX - 6.0f - clearWidth) : hideX;

		HandleHeaderDrag(GetCurrentWindow(), pos, actionsX - pos.x);

		drawList->PushClipRect(pos, {actionsX, pos.y + kHeaderHeight}, true);
		Label({pos.x + 14.0f, pos.y}, kHeaderHeight, title, boldFont, 18.0f, light);

		const float badgeX = pos.x + 22.0f + Width(title, boldFont, 18.0f);
		if (transcript) {
			Badge({badgeX, pos.y + kHeaderItemOffsetY}, badge);
		} else {
			Label({badgeX, pos.y}, kHeaderHeight, badge, monoFont, 14.0f, muted);
		}
		drawList->PopClipRect();

		bool clearClicked = false;
		if (transcript)
			clearClicked = HeaderButton("Очистить", {actionsX, pos.y + kHeaderItemOffsetY}, clearWidth, 15.0f);

		if (HeaderButton("—", {hideX, pos.y + kHeaderItemOffsetY}, 20.0f, 17.0f))
			open = false;

		SetCursorScreenPos({pos.x, pos.y + kHeaderHeight});
		return clearClicked;
	}

	bool BeginBody(const char* id, float height) {
		PushStyleVar(ImGuiStyleVar_WindowPadding, {kBodyPadding, kBodyPadding});
		const bool visible = BeginChild(id, {0.0f, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
		PopStyleVar();

		ImGuiWindow* childWindow = GetCurrentWindow();
		if (childWindow->ScrollbarY)
			OverlayInputRects().push_back(GetWindowScrollbarRect(childWindow, ImGuiAxis_Y));

		return visible;
	}
}
