#pragma once
#include <span>

using namespace std;

struct OptionItem {
	const char* id;
	const char* label;
	const char* badge;
};

span<const OptionItem> GetAiModels();
span<const OptionItem> GetTranslationOptions();
span<const OptionItem> GetUpdateChannels();

const OptionItem& GetAiModel(int index);
const OptionItem& GetTranslationOption(int index);
const OptionItem& GetUpdateChannel(int index);
