#include "Prompts.h"
#include <algorithm>
#include <iomanip>
#include <fstream>

using namespace std;


PromptLibrary DefaultPrompts() {
	return {{
		{"Технический ассистент", "Сжатые тезисы и примеры кода C++/WinAPI",
		 "Отвечай максимально сжато, списком фактов и примерами кода C++/WinAPI.", {}},
		{"Собеседование", "Структурированные ответы Senior уровня",
		 "Отвечай как Senior разработчик: точно, структурно, с указанием компромиссов.", {}},
		{"Переводчик и резюме", "Контекстный перевод и фиксация договоренностей",
		 "Переводи смысл реплик и фиксируй ключевые договоренности и задачи.", {}}
	}};
}

void WritePrompts(ostream& output, const PromptLibrary& library) {
	output << "[prompts-v1]\n" << library.selected << ' ' << library.items.size() << '\n';

	for (const SystemPrompt& prompt : library.items) {
		output << quoted(prompt.title) << ' ' << quoted(prompt.summary) << ' '
			<< quoted(prompt.instruction) << ' ' << prompt.files.size() << '\n';

		for (const auto& path : prompt.files) {
			const auto utf8 = path.u8string();
			output << quoted(string(utf8.begin(), utf8.end())) << '\n';
		}
	}
}

bool ReadPrompts(istream& input, PromptLibrary& library) {
	PromptLibrary loaded;
	size_t count;
	if (!(input >> loaded.selected >> count) || count == 0 || loaded.selected >= count)
		return false;

	for (size_t i = 0; i < count; ++i) {
		SystemPrompt prompt;
		size_t fileCount;
		if (!(input >> quoted(prompt.title) >> quoted(prompt.summary) >> quoted(prompt.instruction) >> fileCount))
			return false;

		for (size_t j = 0; j < fileCount; ++j) {
			string path;
			if (!(input >> quoted(path)))
				return false;

			try {
				prompt.files.emplace_back(filesystem::u8path(path));
			} catch (const filesystem::filesystem_error&) {
				continue;
			}
		}
		loaded.items.push_back(move(prompt));
	}

	library = move(loaded);
	return true;
}

bool PrunePromptFiles(PromptLibrary& library) {
	bool changed = false;
	for (auto& prompt : library.items) {
		const size_t removed = erase_if(prompt.files, [](const filesystem::path& path) {
			error_code error;
			const auto status = filesystem::status(path, error);
			return status.type() == filesystem::file_type::not_found ||
				(!error && !filesystem::is_regular_file(status));
		});
		changed |= removed != 0;
	}
	return changed;
}
