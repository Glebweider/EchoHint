#pragma once
#include "AppOptions.h"
#include <array>

namespace AppConfig {
	inline constexpr char kClientVersion[] = "v2.4.1";

	// HTTPS-страница загрузки на сервере проекта. Задаётся перед сборкой.
	inline constexpr wchar_t kUpdateUrl[] = L"";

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

	inline constexpr std::array<OptionItem, 3> kAiModels = {
		{
			{"gemini-2.5-flash", "gemini-2.5-flash", "2.5-flash"},
			{"gemini-2.5-pro", "gemini-2.5-pro", "2.5-pro"},
			{"gpt-4o", "gpt-4o", "gpt-4o"}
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
