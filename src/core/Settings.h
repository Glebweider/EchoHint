#pragma once

struct UiState;

void LoadSettings(UiState& state);
bool SaveSettings(const UiState& state);

void MarkSettingsChanged();
void UpdateSettings(const UiState& state);
void FlushSettings(const UiState& state);