#pragma once
#include "core/AudioSources.h"
#include "core/Prompts.h"
#include <cstdint>
#include <string>
#include <vector>
#include <map>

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
	bool hasUpdate = false;
	bool showMain = true;
	bool showTranscript = true;
	bool showAnswers = true;
	bool capturingRegion = false;

	float opacity = 0.9f;
	PinnedMode pinnedMode = PinnedMode::ViewOnly;

	std::map<std::string, std::string> apiTokens;
	std::string legacyEncryptedKey;
	char localModel[128] = "qwen2.5:3b";
	int modelIndex = 0;
	int translationIndex = 0;
	int updateChannel = 0;
	bool checkingUpdates = false;

	std::vector<AttachedImage> pendingImages;
	AudioState audio;
	PromptLibrary prompts = DefaultPrompts();
};
