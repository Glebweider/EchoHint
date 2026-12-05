#pragma once
#include <string_view>


using std::string_view;

enum class LogLevel {
	Info,
	Warning,
	Error
};

void LogEvent(string_view event, LogLevel level = LogLevel::Info, string_view category = "App") noexcept;

inline void LogInfo(string_view category, string_view event) noexcept {
	LogEvent(event, LogLevel::Info, category);
}

inline void LogWarning(string_view category, string_view event) noexcept {
	LogEvent(event, LogLevel::Warning, category);
}

inline void LogError(string_view category, string_view event) noexcept {
	LogEvent(event, LogLevel::Error, category);
}
