#include "core/Log.h"

#include <windows.h>
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <vector>


using namespace std;
using filesystem::path;

namespace {
	constexpr size_t kMaxArchiveLogs = 50;
	constexpr uintmax_t kMaxLogBytes = 2 * 1024 * 1024;

	const char* LevelTag(LogLevel level) {
		switch (level) {
			case LogLevel::Info: return "[Info]";
			case LogLevel::Warning: return "[Warning]";
			case LogLevel::Error: return "[Error]";
		}
		return "[Info]";
	}

	wstring MakeArchiveName(const path& folder) {
		const time_t now = time(nullptr);
		tm local{};
		localtime_s(&local, &now);

		wstringstream name;
		name << put_time(&local, L"%Y-%m-%d_%H-%M-%S");

		path candidate = folder / (name.str() + L".log");
		error_code error;
		for (int i = 1; exists(candidate, error); ++i) {
			candidate = folder / (name.str() + L"_" + to_wstring(i) + L".log");
		}
		return candidate.wstring();
	}

	void PruneOldLogs(const path& folder) {
		struct LogEntry {
			path filePath;
			filesystem::file_time_type modified;
		};

		vector<LogEntry> archives;
		error_code error;

		for (const auto& entry : filesystem::directory_iterator(folder, error)) {
			if (!entry.is_regular_file(error))
				continue;

			const path& p = entry.path();
			if (p.extension() != L".log" || p.filename() == L"latest.log")
				continue;

			archives.push_back({p, entry.last_write_time(error)});
		}

		if (archives.size() <= kMaxArchiveLogs)
			return;

		sort(archives.begin(), archives.end(), [](const LogEntry& a, const LogEntry& b) {
			return a.modified < b.modified;
		});

		const size_t toDelete = archives.size() - kMaxArchiveLogs;
		for (size_t i = 0; i < toDelete; ++i) {
			filesystem::remove(archives[i].filePath, error);
		}
	}
}

void LogEvent(string_view event, LogLevel level, string_view category) noexcept {
	try {
		static mutex logMutex;
		lock_guard guard(logMutex);

		wchar_t directory[32768];
		const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", directory, 32768);
		if (length == 0 || length >= 32768)
			return;

		const path folder = path(directory) / L"EchoHint" / L"logs";
		create_directories(folder);

		const path latestFile = folder / L"latest.log";
		error_code error;

		// При первом событии за запуск переименовываем прошлый latest.log и чистим папку, если > 50 архивов.
		static bool rotated = false;
		if (!rotated) {
			rotated = true;
			if (exists(latestFile, error) && file_size(latestFile, error) > 0)
				MoveFileExW(latestFile.c_str(), MakeArchiveName(folder).c_str(), MOVEFILE_REPLACE_EXISTING);

			PruneOldLogs(folder);
		}

		// Защита от слишком большого файла в рамках одной долгой сессии.
		if (exists(latestFile, error) && file_size(latestFile, error) >= kMaxLogBytes) {
			MoveFileExW(latestFile.c_str(), MakeArchiveName(folder).c_str(), MOVEFILE_REPLACE_EXISTING);
			PruneOldLogs(folder);
		}

		const bool isNewFile = !exists(latestFile, error) || file_size(latestFile, error) == 0;
		const time_t now = time(nullptr);
		tm local{};
		localtime_s(&local, &now);

		ofstream out(latestFile, ios::app);
		if (isNewFile)
			out << "=== " << put_time(&local, "%Y-%m-%d") << " ===\n";

		out << LevelTag(level) << " [" << (category.empty() ? "App" : category) << "] – "
			<< put_time(&local, "%H:%M:%S") << ": " << event << '\n';
	} catch (...) {
		// Логирование никогда не должно ронять приложение.
	}
}
