#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

struct SystemPrompt {
	std::string title;
	std::string summary;
	std::string instruction;
	std::vector<std::filesystem::path> files;
};

struct PromptLibrary {
	std::vector<SystemPrompt> items;
	size_t selected = 0;
};

// Возвращает набор стандартных промптов для первого запуска приложения.
PromptLibrary DefaultPrompts();

void WritePrompts(std::ostream& output, const PromptLibrary& library);
bool ReadPrompts(std::istream& input, PromptLibrary& library);
bool PrunePromptFiles(PromptLibrary& library);
