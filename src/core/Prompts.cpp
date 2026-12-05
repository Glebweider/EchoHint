#include "core/Prompts.h"
#include "core/Log.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <string>


using namespace std;
using namespace filesystem;

PromptLibrary DefaultPrompts() {
	PromptLibrary library;
	library.items.push_back({
		"Технический ассистент",
		"Краткие и точные ответы по коду и архитектуре",
		"Отвечай кратко, по делу и на русском языке. Если нужен код — приводи минимальный рабочий пример.",
		{}
	});

	library.items.push_back({
		"Переводчик и резюме",
		"Перевод речи и выделение ключевых мыслей",
		"Переводи текст естественно на русский язык и выделяй главные тезисы.",
		{}
	});

	library.selected = 0;
	return library;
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
	LogInfo("Prompts", "Загрузка системных промптов...");
	PromptLibrary loaded;
	size_t count = 0;
	if (!(input >> loaded.selected >> count) || count == 0 || loaded.selected >= count) {
		LogWarning("Prompts", "Некорректный заголовок секции промптов");
		return false;
	}

	for (size_t i = 0; i < count; ++i) {
		SystemPrompt prompt;
		size_t fileCount = 0;
		if (!(input >> quoted(prompt.title) >> quoted(prompt.summary) >> quoted(prompt.instruction) >>
			fileCount)) {
			LogWarning("Prompts", "Ошибка чтения промпта #" + to_string(i));
			return false;
		}

		for (size_t j = 0; j < fileCount; ++j) {
			string path;
			if (!(input >> quoted(path))) {
				LogWarning("Prompts", "Ошибка чтения пути файла в промпте \"" + prompt.title + "\"");
				return false;
			}

			try {
				prompt.files.emplace_back(u8path(path));
			} catch (const filesystem_error&) {
				LogWarning("Prompts", "Пропущен некорректный путь: " + path);
				continue;
			}
		}
		loaded.items.push_back(move(prompt));
	}

	library = move(loaded);
	LogInfo("Prompts", "Загружено промптов: " + to_string(library.items.size()));
	return true;
}

bool PrunePromptFiles(PromptLibrary& library) {
	bool changed = false;
	for (auto& prompt : library.items) {
		const size_t removed = erase_if(prompt.files, [](const path& filePath) {
			error_code error;
			const auto fileStatus = filesystem::status(filePath, error);
			return fileStatus.type() == file_type::not_found || (!error && !is_regular_file(fileStatus));
		});

		if (removed != 0) {
			LogInfo("Prompts", "Удалено недоступных файлов из \"" + prompt.title + "\": " + to_string(removed));
			changed = true;
		}
	}
	return changed;
}
