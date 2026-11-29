#pragma once
#include "core/AudioSources.h"

using namespace std;


// Vladcock Это нужно для хранения всех параметро UI компонентов
struct UiState {
	bool showTranscript = true;
	bool showAnswers = true;
	AudioState audio;
};
