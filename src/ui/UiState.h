#pragma once
#include "core/AudioSources.h"
#include "core/Prompts.h"
#include <cstdint>
#include <string>
#include <vector>

enum class PinnedMode {
	ViewOnly,
	Functional
};

struct ID3D11ShaderResourceView;
struct AttachedImage {
	std::string name;
	int width = 0;
	int height = 0;
	bool removeAfterRender = false;
	std::vector<uint8_t> pngBytes;
	ID3D11ShaderResourceView* texture = nullptr;
};

struct UiState {
	bool hideApp = false;
	bool showMain = true;
	bool showTranscript = true;
	bool showAnswers = true;
	bool capturingRegion = false;

	float opacity = 0.9f;
	PinnedMode pinnedMode = PinnedMode::ViewOnly;

	char apiKey[256]{};
	int modelIndex = 0;
	int translationIndex = 0;
	int updateChannel = 0;
	bool checkingUpdates = false;

	std::vector<AttachedImage> pendingImages;
	AudioState audio;
	PromptLibrary prompts = DefaultPrompts();
};
