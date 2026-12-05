#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Platform {
	using std::wstring, std::string, std::vector, std::string_view, std::wstring_view, std::filesystem::path;
	// Переводит строку из UTF-8 (обычный string для ImGui/JSON) в UTF-16 (wstring для Win32 API).
	wstring Utf8ToWide(string_view text);

	// Переводит строку из UTF-16 (Win32 API) обратно в UTF-8 (string).
	string WideToUtf8(wstring_view text);

	// Открывает стандартный проводник Windows для выбора одного или нескольких файлов.
	vector<path> OpenFilesDialog(const wchar_t* title);

	// Открывает стандартный диалог Windows "Сохранить как..." для Markdown-файла.
	// Возвращает пустой путь, если пользователь нажал "Отмена".
	path SaveMarkdownDialog(const wchar_t* defaultFileName);
}
