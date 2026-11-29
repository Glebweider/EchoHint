#pragma once
#include "core/AudioSources.h"

struct UiState {
	bool hideApp = false;
	bool showMain = true;
	bool showTranscript = true;
	bool showAnswers = true;

	float opacity = 0.8f;

	AudioState audio;
};
