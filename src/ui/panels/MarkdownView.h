#pragma once

#include "imgui.h"
#include <string>

// Убирает лишнее экранирование markdown (например, \*\* или &#x20;), которое иногда присылают модели.
std::string NormalizeMarkdownReply(std::string reply);

// Отрисовывает текст с поддержкой базового Markdown (заголовки, списки, **жирный**, ```код```)
// и возвращает нижнюю Y-координату после отрисовки.
float DrawMarkdownContent(const std::string& text, ImVec2 startPos, float width, bool enableFormatting);
