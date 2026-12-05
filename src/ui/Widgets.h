#pragma once

#include <imgui_internal.h>
#include <string>
#include <vector>

enum class ToolbarIcon { SelectText, Transcript, Answers, Document, Download, Settings, Hide, None };

enum class ToolbarStyle { Normal, Active, Update, Light, Gray };

enum class ToolbarMark { None, Arrow, BlueDot, YellowDot };

std::string FitLabel(const char* value, ImFont* font, float size, float width);
void DrawArrow(ImVec2 center, ImU32 color, bool open = false);
bool DrawToolbarButton(const char* label, ToolbarIcon icon, ToolbarStyle style = ToolbarStyle::Normal,
						ToolbarMark mark = ToolbarMark::None);
void DrawToolbarIcon(ToolbarIcon icon, ImVec2 start, ImU32 color);

// Глобальный список прямоугольников на текущем кадре, которые должны перехватывать клики мыши.
// Всё, что не попало в этот список, пропускает клики в окна под оверлеем.
std::vector<ImRect>& OverlayInputRects();
void RegisterInputItem();
void RegisterInputWindow();

void DrawMessage(const char* id, const char* text);
