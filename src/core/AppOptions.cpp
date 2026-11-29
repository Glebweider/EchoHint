#include "core/AppOptions.h"
#include <algorithm>
#include <array>

using namespace std;


namespace {
	constexpr array<OptionItem, 3> kAiModels = {
		{
			{"gemini-2.5-flash", "gemini-2.5-flash", "2.5-flash"},
			{"gemini-2.5-pro", "gemini-2.5-pro", "2.5-pro"},
			{"gpt-4o", "gpt-4o", "gpt-4o"}
		}
	};

	constexpr array<OptionItem, 3> kTranslations = {
		{
			{"en-ru", "EN → RU", "EN → RU"},
			{"ru-en", "RU → EN", "RU → EN"},
			{"auto", "Автовыбор", "AUTO"}
		}
	};

	constexpr array<OptionItem, 2> kUpdateChannels = {
		{
			{"stable", "Stable (Релизы)", "Stable"},
			{"beta", "Beta (Ранний доступ)", "Beta"}
		}
	};
}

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
