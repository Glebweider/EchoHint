#include "ToolbarPopover.h"
#include "WidgetPanel.h"
#include "ui/Widgets.h"
#include <algorithm>

using namespace ImGui;
using namespace WidgetPanel;
using namespace std;


void DrawToolbarPopover(const char* id, UiState& state, void (*drawContent)(UiState&)) {
	if (!IsPopupOpen(id))
		return;

	const ImVec2 anchor = GetItemRectMax();
	const auto* viewport = GetMainViewport();
	const float menuWidth = min(322.0f, viewport->WorkSize.x - 16);
	const float buttonCenter = (GetItemRectMin().x + anchor.x) * 0.5f;
	const float left = clamp(buttonCenter - menuWidth * 0.5f, viewport->WorkPos.x + 8,
							viewport->WorkPos.x + viewport->WorkSize.x - menuWidth - 8);
	
	SetNextWindowPos({left, anchor.y + 8});
	SetNextWindowSizeConstraints({menuWidth, 0}, {
									menuWidth, max(120.f, viewport->WorkPos.y + viewport->WorkSize.y - anchor.y - 22)
								});
	
	PushStyleVar(ImGuiStyleVar_PopupRounding, 16);
	PushStyleVar(ImGuiStyleVar_WindowPadding, {15, 15});
	PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 12});
	PushStyleVar(ImGuiStyleVar_FrameRounding, 8);
	PushStyleVar(ImGuiStyleVar_FramePadding, {8, 5});
	PushStyleColor(ImGuiCol_PopupBg, IM_COL32(18, 20, 28, 255));
	PushStyleColor(ImGuiCol_Button, IM_COL32(255, 255, 255, 25));
	PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(255, 255, 255, 50));
	PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 102));

	if (BeginPopup(id, ImGuiWindowFlags_NoMove)) {
		RegisterInputWindow();
		PushFont(regularFont, 17.0f);
		
		drawContent(state);
		
		PopFont();
		EndPopup();
	}

	PopStyleColor(4);
	PopStyleVar(5);
}
