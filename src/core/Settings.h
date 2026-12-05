#pragma once

struct UiState;

void LoadSettings(UiState& state);
bool SaveSettings(const UiState& state);
void MarkSettingsChanged();
void UpdateSettings(UiState& state);
void FlushSettings(const UiState& state);
