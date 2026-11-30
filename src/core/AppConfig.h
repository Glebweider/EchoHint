#pragma once
#include "AppOptions.h"
#include <array>

namespace AppConfig {
	inline constexpr char kClientVersion[] = "v1.0.0";
	inline constexpr wchar_t kUpdateUrl[] = L""; // API Update

	struct Release {
		const char* version;
		const char* packageSize;
	};

	inline constexpr Release kStable = {"v2.5.0", "14.8 МБ"};
	inline constexpr Release kBeta = {"v2.6.0-beta.2", "16.2 МБ"};
	inline constexpr std::array<const char*, 3> kReleaseNotes = {
		"Ускорен захват WASAPI Loopback без задержек",
		"Улучшен OCR-движок для мелких шрифтов",
		"Оптимизация прозрачности WS_EX_LAYERED"
	};

	inline constexpr wchar_t kOllamaHost[] = L"127.0.0.1";
	inline constexpr unsigned short kOllamaPort = 11434;
	inline constexpr wchar_t kDeepSeekHost[] = L"api.deepseek.com";

	inline constexpr std::array<OptionItem, 3> kAiModels = {
		{
			{"ollama", "Ollama (локально)", "Ollama"},
			{"deepseek-flash", "DeepSeek Flash", "DeepSeek Flash"},
			{"deepseek-v4-pro", "DeepSeek Pro", "DeepSeek Pro"}
		}
	};

	inline constexpr std::array<OptionItem, 3> kTranslations = {
		{
			{"en-ru", "EN → RU", "EN → RU"},
			{"ru-en", "RU → EN", "RU → EN"},
			{"auto", "Автовыбор", "AUTO"}
		}
	};

	inline constexpr std::array<OptionItem, 2> kUpdateChannels = {
		{
			{"stable", "Stable (Релизы)", "Stable"},
			{"beta", "Beta (Ранний доступ)", "Beta"}
		}
	};
}
