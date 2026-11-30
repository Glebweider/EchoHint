#pragma once
#include <span>

struct OptionItem {
	const char* id;
	const char* label;
	const char* badge;
};

std::span<const OptionItem> GetAiModels();
std::span<const OptionItem> GetTranslationOptions();
std::span<const OptionItem> GetUpdateChannels();

const OptionItem& GetAiModel(int index);
const OptionItem& GetTranslationOption(int index);
const OptionItem& GetUpdateChannel(int index);
