#pragma once

struct UiState;

void DrawToolbarPopover(const char* id, UiState& state, void (*drawContent)(UiState&));
