#pragma once
#include <imgui.h>


enum class ToolbarIcon { SelectText, Transcript, Answers, Document, Download, Settings, Hide };

enum class ToolbarStyle { Normal, Active, Update, Light };

enum class ToolbarMark { None, Arrow, BlueDot, YellowDot };

void DrawArrow(ImVec2 center, ImU32 color, bool open = false);
bool DrawToolbarButton(const char* label, ToolbarIcon icon, ToolbarStyle style = ToolbarStyle::Normal,
						ToolbarMark mark = ToolbarMark::None);
