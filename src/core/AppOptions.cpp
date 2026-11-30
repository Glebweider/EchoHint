#include "core/AppOptions.h"
#include <algorithm>
#include "core/AppConfig.h"

using namespace std;


using namespace AppConfig;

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
