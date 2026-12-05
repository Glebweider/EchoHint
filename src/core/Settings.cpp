#include "core/Settings.h"
#include "core/AppOptions.h"
#include "core/Log.h"
#include "core/Prompts.h"
#include "platform/WinCrypto.h"
#include "ui/UiState.h"

#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#pragma comment(lib, "crypt32.lib")

namespace {
	using namespace std;
	using filesystem::path, filesystem::create_directories;
	using Platform::ProtectStringHex, Platform::UnprotectStringHex;
	using SettingsClock = chrono::steady_clock;

	bool gSettingsChanged = false;
	SettingsClock::time_point gSaveAfter{};

	const path& GetSettingsPath() {
		static const path localPath = []() -> path {
			PWSTR localAppData = nullptr;
			if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)))
				return {};

			path folder = path(localAppData) / L"EchoHint";
			CoTaskMemFree(localAppData);

			error_code error;
			create_directories(folder, error);
			if (error)
				return {};

			return folder / L"settings.ini";
		}();

		return localPath;
	}

	template <typename T> T ReadNumber(const string& value, T current, T minimum, T maximum) {
		istringstream input(value);
		input.imbue(locale::classic());

		T number{};
		if (!(input >> number) || !isfinite(static_cast<double>(number)))
			return current;

		input >> ws;
		if (!input.eof())
			return current;

		return clamp(number, minimum, maximum);
	}
}

void MarkSettingsChanged() {
	gSettingsChanged = true;
	gSaveAfter = SettingsClock::now() + chrono::milliseconds(500);
}

void UpdateSettings(UiState& state) {
	static auto nextFileCheck = SettingsClock::now();
	if (SettingsClock::now() >= nextFileCheck) {
		nextFileCheck = SettingsClock::now() + chrono::seconds(5);
		if (PrunePromptFiles(state.prompts))
			MarkSettingsChanged();
	}

	if (!gSettingsChanged || SettingsClock::now() < gSaveAfter)
		return;

	if (SaveSettings(state)) {
		gSettingsChanged = false;
	} else {
		gSaveAfter = SettingsClock::now() + chrono::seconds(5);
		OutputDebugStringW(L"EchoHint: не удалось сохранить настройки\n");
		LogWarning("Settings", "Не удалось сохранить настройки, повтор через 5 сек");
	}
}

void FlushSettings(const UiState& state) {
	if (!gSettingsChanged)
		return;

	if (SaveSettings(state)) {
		gSettingsChanged = false;
	} else {
		OutputDebugStringW(L"EchoHint: не удалось сохранить настройки при выходе\n");
		LogWarning("Settings", "Не удалось сохранить настройки при выходе");
	}
}

void LoadSettings(UiState& state) {
	LogInfo("Settings", "Инициализация загрузки настроек");
	ifstream file(GetSettingsPath());
	if (!file) {
		LogInfo("Settings", "Файл settings.ini не найден, используются настройки по умолчанию");
	}

	string line;
	while (getline(file, line)) {
		if (line == "[prompts-v1]") {
			ReadPrompts(file, state.prompts);
			if (PrunePromptFiles(state.prompts))
				MarkSettingsChanged();
			break;
		}

		const size_t eq = line.find('=');
		if (eq == string::npos)
			continue;

		const string key = line.substr(0, eq);
		const string val = line.substr(eq + 1);

		const bool isSecret = (key == "apiKey" || key == "speechTerms" || key.starts_with("apiToken."));
		LogInfo("Settings", "Загружен параметр: " + key + " = " + (isSecret ? "[скрыто]" : val));

		if (key == "showMain") {
			state.showMain = (val == "1");
		} else if (key == "showTranscript") {
			state.showTranscript = (val == "1");
		} else if (key == "showAnswers") {
			state.showAnswers = (val == "1");
		} else if (key == "opacity") {
			state.opacity = ReadNumber(val, state.opacity, 0.35f, 1.0f);
		} else if (key == "pinnedMode") {
			state.pinnedMode = static_cast<PinnedMode>(ReadNumber(val, static_cast<int>(state.pinnedMode), 0, 1));
		} else if (key == "chatModel") {
			const auto models = GetAiModels();
			for (size_t i = 0; i < models.size(); ++i) {
				if (val == models[i].id ||
					((val == "gemini" || val == "gemini-4-hydrogen") && string_view(models[i].id) ==
						"gemini-3.5-flash")) {
					state.modelIndex = static_cast<int>(i);
				}
			}
		} else if (key == "ollamaModel") {
			strncpy_s(state.localModel, val.c_str(), _TRUNCATE);
		} else if (key == "whisperModel") {
			state.whisperModel = val;
		} else if (key == "speechTerms") {
			state.speechTerms = val;
		} else if (key == "speechLanguage") {
			const auto languages = GetTranslationOptions();
			for (size_t i = 0; i < languages.size(); ++i) {
				if (val == languages[i].id)
					state.translationIndex = static_cast<int>(i);
			}
		} else if (key == "translationIndex") {
			state.translationIndex = ReadNumber(val, state.translationIndex, 0,
												static_cast<int>(GetTranslationOptions().size()) - 1);
		} else if (key == "updateChannel") {
			state.updateChannel = ReadNumber(val, state.updateChannel, 0,
											static_cast<int>(GetUpdateChannels().size()) - 1);
		} else if (key == "apiKey") {
			state.legacyEncryptedKey = val;
		} else if (key.starts_with("apiToken.")) {
			state.apiTokens[key.substr(9)] = UnprotectStringHex(val);
		}
	}

	// Гарантируем, что библиотека промптов никогда не останется пустой (защита от падения при первом запуске).
	if (state.prompts.items.empty()) {
		state.prompts = DefaultPrompts();
		MarkSettingsChanged();
		LogInfo("Settings", "Созданы стандартные промпты по умолчанию");
	}

	if (state.prompts.selected >= state.prompts.items.size())
		state.prompts.selected = 0;

	LogInfo("Settings", "Все параметры загружены");
}

bool SaveSettings(const UiState& state) {
	LogInfo("Settings", "Сохранение настроек...");

	const path& localPath = GetSettingsPath();
	if (localPath.empty()) {
		LogError("Settings", "Не удалось определить путь к settings.ini");
		return false;
	}

	map<string, string> encryptedTokens;
	for (const auto& [provider, token] : state.apiTokens) {
		encryptedTokens[provider] = ProtectStringHex(token);
		if (!token.empty() && encryptedTokens[provider].empty()) {
			LogError("Settings", "Ошибка шифрования API-ключа для " + provider);
			return false;
		}
	}

	path tempPath = localPath;
	tempPath += L"." + to_wstring(GetCurrentProcessId()) + L".tmp";

	ofstream file(tempPath, ios::trunc);
	if (!file) {
		LogError("Settings", "Не удалось создать временный файл настроек");
		return false;
	}

	file << "showMain=" << state.showMain << '\n';
	file << "showTranscript=" << state.showTranscript << '\n';
	file << "showAnswers=" << state.showAnswers << '\n';
	file << "opacity=" << state.opacity << '\n';
	file << "pinnedMode=" << static_cast<int>(state.pinnedMode) << '\n';
	file << "chatModel=" << GetAiModel(state.modelIndex).id << '\n';
	file << "whisperModel=" << state.whisperModel << '\n';
	file << "speechTerms=" << state.speechTerms << '\n';
	file << "speechLanguage=" << GetTranslationOption(state.translationIndex).id << '\n';
	file << "updateChannel=" << state.updateChannel << '\n';
	file << "ollamaModel=" << state.localModel << '\n';

	if (!state.legacyEncryptedKey.empty())
		file << "apiKey=" << state.legacyEncryptedKey << '\n';

	for (const auto& [provider, cipher] : encryptedTokens) {
		file << "apiToken." << provider << '=' << cipher << '\n';
	}

	WritePrompts(file, state.prompts);
	file.close();

	if (file && MoveFileExW(tempPath.c_str(), localPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
		LogInfo("Settings", "Настройки сохранены");
		return true;
	}

	LogError("Settings", "Ошибка записи или замены файла settings.ini");
	DeleteFileW(tempPath.c_str());
	return false;
}
