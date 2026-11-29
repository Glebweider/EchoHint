#pragma once
#include <imgui_internal.h>
#include <vector>


enum class ToolbarIcon { SelectText, Transcript, Answers, Document, Download, Settings, Hide, None };

enum class ToolbarStyle { Normal, Active, Update, Light, Gray };

enum class ToolbarMark { None, Arrow, BlueDot, YellowDot };

void DrawArrow(ImVec2 center, ImU32 color, bool open = false);
bool DrawToolbarButton(const char* label, ToolbarIcon icon, ToolbarStyle style = ToolbarStyle::Normal,
						ToolbarMark mark = ToolbarMark::None);

std::vector<ImRect>& OverlayInputRects();
void RegisterInputItem();
void RegisterInputWindow();
void DrawMessage(const char* id, const char* text);
void DrawToolbarIcon(ToolbarIcon icon, ImVec2 start, ImU32 color);
