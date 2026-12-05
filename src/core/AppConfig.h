#pragma once

#include "core/AppOptions.h"
#include <array>

namespace AppConfig {
	using std::array;

	inline constexpr char kClientVersion[] = "v1.0.0";
	inline constexpr wchar_t kUpdateUrl[] = L""; // URL для страницы релизов

	struct Release {
		const char* version;
		const char* packageSize;
	};

	inline constexpr Release kStable = {"v2.5.0", "14.8 МБ"};
	inline constexpr Release kBeta = {"v2.6.0-beta.2", "16.2 МБ"};
	inline constexpr array<const char*, 3> kReleaseNotes = {
		"Ускорен захват WASAPI Loopback без задержек",
		"Улучшен OCR-движок для мелких шрифтов",
		"Оптимизация прозрачности WS_EX_LAYERED"
	};

	inline constexpr wchar_t kOllamaHost[] = L"127.0.0.1";
	inline constexpr unsigned short kOllamaPort = 11434;
	inline constexpr wchar_t kDeepSeekHost[] = L"api.deepseek.com";

	inline constexpr wchar_t kGeminiHost[] = L"generativelanguage.googleapis.com";
	inline constexpr wchar_t kGeminiPath[] = L"/v1beta/openai/chat/completions";

	inline constexpr array<OptionItem, 8> kAiModels = {
		{
			{"ollama", "Ollama (локально)", "Ollama"},
			{"deepseek-flash", "DeepSeek Flash", "DeepSeek Flash"},
			{"deepseek-v4-pro", "DeepSeek Pro", "DeepSeek Pro"},
			{"gemini-3.5-flash", "Gemini 3.5 Flash", "3.5 Flash"},
			{"gemini-3.1-flash-lite", "Gemini 3.1 Flash Lite", "3.1 Flash Lite"},
			{"gemini-3.5-flash-lite", "Gemini 3.5 Flash Lite", "3.5 Flash Lite"},
			{"gemini-3.7-flash", "Gemini 3.7 Flash", "3.7 Flash"},
			{"gemini-3.8-flash", "Gemini 3.8 Flash", "3.8 Flash"}
		}
	};

	inline constexpr array<OptionItem, 4> kTranslations = {
		{
			{"en", "English", "EN"},
			{"ru", "Русский", "RU"},
			{"auto", "Автоопределение", "AUTO"},
			{"uk", "Українська", "UK"}
		}
	};

	inline constexpr array<OptionItem, 2> kUpdateChannels = {
		{
			{"stable", "Stable (Релизы)", "Stable"},
			{"beta", "Beta (Ранний доступ)", "Beta"}
		}
	};
}
