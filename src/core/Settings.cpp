#include <windows.h>
#include <shlobj.h>

#include "core/Settings.h"
#include "ui/UiState.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace std;
using namespace chrono;


using SettingsClock = steady_clock;

static bool settingsChanged = false;
static SettingsClock::time_point saveAfter;

// Вызывается в момент изменения любой сохраняемой настройки.
void MarkSettingsChanged() {
	settingsChanged = true;
	saveAfter = SettingsClock::now() + milliseconds(500);
}

// Вызывается каждый кадр. Пока изменений нет, проверяет только один bool.
void UpdateSettings(const UiState& state) {
	if (!settingsChanged || (SettingsClock::now() < saveAfter))
		return;

	if (SaveSettings(state)) {
		settingsChanged = false;
	} else {
		// Если файл временно недоступен, повторяем через 5 секунд
		saveAfter = SettingsClock::now() + seconds(5);
		OutputDebugStringW(L"EchoHint: не удалось сохранить настройки\n");
	}
}

// При обычном закрытии сохраняем сразу, даже если полсекунды ещё не прошло
void FlushSettings(const UiState& state) {
	if (!settingsChanged)
		return;

	if (SaveSettings(state)) {
		settingsChanged = false;
	} else {
		OutputDebugStringW(L"EchoHint: не удалось сохранить настройки при выходе\n");
	}
}

// Получаем путь один раз за запуск программы
static const fs::path& GetSettingsPath() {
	static const fs::path path = []() -> fs::path {
		PWSTR localAppData = nullptr;

		if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)))
			return {};

		fs::path folder = fs::path(localAppData) / L"EchoHint";
		CoTaskMemFree(localAppData);

		error_code error;
		create_directories(folder, error);
		if (error)
			return {};

		return folder / L"settings.ini";
	}();

	return path;
}

void LoadSettings(UiState& state) {
	ifstream file(GetSettingsPath());
	string line;

	// При первом запуске файла ещё нет.
	// Тогда поля сохраняют значения, заданные в UiState.h.
	while (getline(file, line)) {
		if (line == "showTranscript=1")
			state.showTranscript = true;
		if (line == "showTranscript=0")
			state.showTranscript = false;
		if (line == "showAnswers=1")
			state.showAnswers = true;
		if (line == "showAnswers=0")
			state.showAnswers = false;
	}
}

bool SaveSettings(const UiState& state) {
	const fs::path& path = GetSettingsPath();
	if (path.empty())
		return false;

	// Сначала пишем во временный файл. Если запись сорвётся,
	// предыдущий settings.ini останется целым.
	fs::path temporary = path;
	temporary += L"." + to_wstring(GetCurrentProcessId()) + L".tmp";

	ofstream file(temporary, ios::trunc);
	if (!file) return false;

	file << "showTranscript=" << state.showTranscript << '\n';
	file << "showAnswers=" << state.showAnswers << '\n';
	file.close();

	if (file && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
		return true;

	DeleteFileW(temporary.c_str());
	return false;
}
