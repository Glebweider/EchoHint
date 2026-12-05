#pragma once

#include <string>

struct UiState;

bool IsChatRequestPending();
void AskAboutTranscript(const std::string& text, UiState& state);

void UpdateChatRequests(UiState& state);
void ShutdownChat();
void DrawAnswersPanel(UiState& state);
