#include "core/AppOptions.h"
#include "core/AppConfig.h"
#include <algorithm>
#include <string_view>


using namespace AppConfig;
using std::span, std::clamp, std::string_view;

span<const OptionItem> GetAiModels() {
	return kAiModels;
}

span<const OptionItem> GetTranslationOptions() {
	return kTranslations;
}

span<const OptionItem> GetUpdateChannels() {
	return kUpdateChannels;
}

const OptionItem& GetAiModel(int index) {
	const int safeIndex = clamp(index, 0, static_cast<int>(kAiModels.size()) - 1);
	return kAiModels[safeIndex];
}

const OptionItem& GetTranslationOption(int index) {
	const int safeIndex = clamp(index, 0, static_cast<int>(kTranslations.size()) - 1);
	return kTranslations[safeIndex];
}

const OptionItem& GetUpdateChannel(int index) {
	const int safeIndex = clamp(index, 0, static_cast<int>(kUpdateChannels.size()) - 1);
	return kUpdateChannels[safeIndex];
}

const char* GetAiProvider(int index) {
	if (index == 0)
		return "ollama";

	return string_view(GetAiModel(index).id).starts_with("gemini-") ? "gemini" : "deepseek";
}
