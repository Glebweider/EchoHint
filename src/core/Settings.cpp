#include <windows.h>
#include <shlobj.h>
#include "core/Settings.h"
#include "ui/UiState.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cmath>
#include <string>
#include <dpapi.h>

#include "AppOptions.h"
#pragma comment(lib, "crypt32.lib")

namespace fs = std::filesystem;
using namespace std;
using namespace chrono;


using SettingsClock = steady_clock;

static bool settingsChanged = false;
static SettingsClock::time_point saveAfter;


void MarkSettingsChanged() {
	settingsChanged = true;
	saveAfter = SettingsClock::now() + milliseconds(500);
}

void UpdateSettings(UiState& state) {
	static auto nextFileCheck = SettingsClock::now();
	if (SettingsClock::now() >= nextFileCheck) {
		nextFileCheck = SettingsClock::now() + seconds(5);
		if (PrunePromptFiles(state.prompts))
			MarkSettingsChanged();
	}

	if (!settingsChanged || (SettingsClock::now() < saveAfter))
		return;

	if (SaveSettings(state)) {
		settingsChanged = false;
	} else {
		saveAfter = SettingsClock::now() + seconds(5);
		OutputDebugStringW(L"EchoHint: не удалось сохранить настройки\n");
	}
}

void FlushSettings(const UiState& state) {
	if (!settingsChanged)
		return;

	if (SaveSettings(state)) {
		settingsChanged = false;
	} else {
		OutputDebugStringW(L"EchoHint: не удалось сохранить настройки при выходе\n");
	}
}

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

string ProtectString(string_view plain) {
	if (plain.empty())
		return {};

	DATA_BLOB in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()))};
	DATA_BLOB out{};

	if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
		return {};

	string hex;
	hex.reserve(out.cbData * 2);
	constexpr char digits[] = "0123456789ABCDEF";
	for (DWORD i = 0; i < out.cbData; ++i) {
		hex.push_back(digits[out.pbData[i] >> 4]);
		hex.push_back(digits[out.pbData[i] & 0x0F]);
	}

	LocalFree(out.pbData);
	return hex;
}

string UnprotectString(string_view hex) {
	if (hex.empty() || hex.size() % 2 != 0)
		return {};

	vector<BYTE> bytes(hex.size() / 2);
	auto fromHex = [](char c) -> int {
		if (c >= '0' && c <= '9') return c - '0';
		if (c >= 'A' && c <= 'F') return c - 'A' + 10;
		if (c >= 'a' && c <= 'f') return c - 'a' + 10;
		return -1;
	};

	for (size_t i = 0; i < bytes.size(); ++i) {
		const int hi = fromHex(hex[i * 2]);
		const int lo = fromHex(hex[i * 2 + 1]);
		if (hi < 0 || lo < 0)
			return {};
		bytes[i] = static_cast<BYTE>((hi << 4) | lo);
	}

	DATA_BLOB in{static_cast<DWORD>(bytes.size()), bytes.data()};
	DATA_BLOB out{};

	if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
		return {};

	string plain(reinterpret_cast<char*>(out.pbData), out.cbData);
	LocalFree(out.pbData);
	return plain;
}

namespace {
	template<typename T>
	T ReadNumber(const string& value, T current, T minimum, T maximum) {
		istringstream input(value);
		input.imbue(locale::classic());

		T number{};
		if (!(input >> number) || !std::isfinite(static_cast<double>(number)))
			return current;

		input >> ws;
		if (!input.eof())
			return current;

		return clamp(number, minimum, maximum);
	}
}

void LoadSettings(UiState& state) {
	ifstream file(GetSettingsPath());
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
		
		if (key == "showMain")
			state.showMain = (val == "1");
		else if (key == "showTranscript")
			state.showTranscript = (val == "1");
		else if (key == "showAnswers")
			state.showAnswers = (val == "1");
		else if (key == "opacity")
			state.opacity = ReadNumber(val, state.opacity, 0.35f, 1.0f);
		else if (key == "pinnedMode")
			state.pinnedMode = static_cast<PinnedMode>(ReadNumber(val, static_cast<int>(state.pinnedMode), 0, 1));
		else if (key == "chatModel") {
			const auto models = GetAiModels();
			for (size_t i = 0; i < models.size(); ++i) {
				if (val == models[i].id)
					state.modelIndex = static_cast<int>(i);
			}
		} else if (key == "ollamaModel")
			strncpy_s(state.localModel, val.c_str(), _TRUNCATE);
		else if (key == "translationIndex")
			state.translationIndex = ReadNumber(val, state.translationIndex, 0, static_cast<int>(GetTranslationOptions().size()) - 1);
		else if (key == "updateChannel")
			state.updateChannel = ReadNumber(val, state.updateChannel, 0, static_cast<int>(GetUpdateChannels().size()) - 1);
		else if (key == "apiKey")
			state.legacyEncryptedKey = val;
		else if (key.starts_with("apiToken."))
			state.apiTokens[key.substr(9)] = UnprotectString(val);
	}
}

bool SaveSettings(const UiState& state) {
	const fs::path& path = GetSettingsPath();
	if (path.empty())
		return false;

	map<string, string> encrypted;
	for (const auto& [provider, token] : state.apiTokens) {
		encrypted[provider] = ProtectString(token);
		if (!token.empty() && encrypted[provider].empty())
			return false;
	}

	fs::path temporary = path;
	temporary += L"." + to_wstring(GetCurrentProcessId()) + L".tmp";

	ofstream file(temporary, ios::trunc);
	if (!file)
		return false;
	
	file << "showMain=" << state.showMain << '\n';
	file << "showTranscript=" << state.showTranscript << '\n';
	file << "showAnswers=" << state.showAnswers << '\n';
	file << "opacity=" << state.opacity << '\n';
	file << "pinnedMode=" << static_cast<int>(state.pinnedMode) << '\n';
	file << "chatModel=" << GetAiModel(state.modelIndex).id << '\n';
	file << "translationIndex=" << state.translationIndex << '\n';
	file << "updateChannel=" << state.updateChannel << '\n';
	file << "ollamaModel=" << state.localModel << '\n';
	
	if (!state.legacyEncryptedKey.empty())
		file << "apiKey=" << state.legacyEncryptedKey << '\n';
	for (const auto& [provider, cipher] : encrypted) {
		file << "apiToken." << provider << '=' << cipher << '\n';
	}
	
	WritePrompts(file, state.prompts);
	file.close();

	if (file && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
		return true;

	DeleteFileW(temporary.c_str());
	return false;
}
