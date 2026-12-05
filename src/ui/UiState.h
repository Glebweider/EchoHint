#pragma once
#include "core/AudioSources.h"
#include "core/Prompts.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>


using std::string, std::vector, std::map, std::filesystem::path;

enum class PinnedMode {
	ViewOnly, // В свёрнутом режиме оверлей полностью пропускает клики мыши
	Functional // В свёрнутом режиме панели продолжают реагировать на клики
};

struct ID3D11ShaderResourceView;

struct AttachedImage {
	string name;
	path path;
	int width = 0;
	int height = 0;
	bool removeAfterRender = false;
	vector<uint8_t> pngBytes;
	ID3D11ShaderResourceView* texture = nullptr;
};

// Общее состояние всего интерфейса (аналог единого Store в TypeScript/React или GameInstance в Unreal).
struct UiState {
	bool hideApp = false;
	bool hasUpdate = false;
	bool showMain = true;
	bool showTranscript = true;
	bool showAnswers = true;
	bool capturingRegion = false;

	float opacity = 0.9f;
	PinnedMode pinnedMode = PinnedMode::ViewOnly;

	map<string, string> apiTokens;
	string legacyEncryptedKey;
	char localModel[128] = "qwen2.5:3b";
	int modelIndex = 0;
	int translationIndex = 2;
	std::string speechTerms;
	std::string whisperModel;
	int updateChannel = 0;
	bool checkingUpdates = false;

	vector<AttachedImage> pendingImages;
	AudioState audio;
	PromptLibrary prompts;
};
