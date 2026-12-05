#pragma once

#include "imgui.h"
#include "ui/UiState.h"

// Отрисовывает всплывающее окно настроек оверлея, API-ключей, модели и прозрачности.
void DrawSettingsPopover(UiState& state, ImVec2 buttonEnd);
