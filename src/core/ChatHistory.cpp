#include "core/ChatHistory.h"
#include "core/Log.h"

#include <windows.h>
#include <shlobj.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>

namespace ChatHistory {

namespace {

using namespace std;
using filesystem::path;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

int64_t CurrentEpoch() {
	return static_cast<int64_t>(time(nullptr));
}

const path& GetChatsDirectory() {
	static const path dir = []() -> path {
		PWSTR localAppData = nullptr;
		if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) {
			return {};
		}
		path folder = path(localAppData) / L"EchoHint" / L"chats";
		CoTaskMemFree(localAppData);

		error_code error;
		filesystem::create_directories(folder, error);
		filesystem::create_directories(folder / L"images", error);
		return error ? path{} : folder;
	}();
	return dir;
}

path GetChatFilePath(const string& chatId) {
	const path& dir = GetChatsDirectory();
	if (dir.empty()) {
		return {};
	}
	return dir / (winrt::to_hstring(chatId).c_str() + wstring(L".json"));
}

string MakeFallbackTitle(const ChatSession& chat) {
	for (const StoredMessage& msg : chat.messages) {
		if (msg.model == "Вы" && !msg.text.empty()) {
			// Берём первую строку и обрезаем до ~36 символов по границам UTF-8.
			string line = msg.text.substr(0, msg.text.find('\n'));
			size_t bytes = 0;
			int chars = 0;
			while (bytes < line.size() && chars < 36) {
				++bytes;
				while (bytes < line.size() && (static_cast<unsigned char>(line[bytes]) & 0xC0) == 0x80) {
					++bytes;
				}
				++chars;
			}
			string title = line.substr(0, bytes);
			if (bytes < line.size()) {
				title += "…";
			}
			return title;
		}
	}
	return "Новый чат";
}

bool WriteChatJsonToDisk(const ChatSession& chat) {
	const path target = GetChatFilePath(chat.id);
	if (target.empty()) {
		return false;
	}

	JsonObject root;
	root.SetNamedValue(L"id", JsonValue::CreateStringValue(winrt::to_hstring(chat.id)));
	root.SetNamedValue(L"title", JsonValue::CreateStringValue(winrt::to_hstring(chat.title)));
	root.SetNamedValue(L"lastOpened", JsonValue::CreateNumberValue(static_cast<double>(chat.lastOpenedEpoch)));

	JsonArray msgArray;
	for (const StoredMessage& msg : chat.messages) {
		JsonObject m;
		m.SetNamedValue(L"model", JsonValue::CreateStringValue(winrt::to_hstring(msg.model)));
		m.SetNamedValue(L"latency", JsonValue::CreateStringValue(winrt::to_hstring(msg.latency)));
		m.SetNamedValue(L"text", JsonValue::CreateStringValue(winrt::to_hstring(msg.text)));

		JsonArray imgs;
		for (const string& img : msg.imageFiles) {
			imgs.Append(JsonValue::CreateStringValue(winrt::to_hstring(img)));
		}
		m.SetNamedValue(L"images", imgs);
		msgArray.Append(m);
	}
	root.SetNamedValue(L"messages", msgArray);

	const string jsonText = winrt::to_string(root.Stringify());
	path tempPath = target;
	tempPath += L"." + to_wstring(GetCurrentProcessId()) + L".tmp";

	ofstream out(tempPath, ios::binary | ios::trunc);
	if (!out.write(jsonText.data(), static_cast<streamsize>(jsonText.size()))) {
		out.close();
		DeleteFileW(tempPath.c_str());
		return false;
	}
	out.close();

	if (MoveFileExW(tempPath.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
		return true;
	}
	DeleteFileW(tempPath.c_str());
	return false;
}

bool ReadChatJsonFromDisk(const path& filePath, ChatSession& outChat) {
	ifstream in(filePath, ios::binary);
	if (!in) {
		return false;
	}
	ostringstream ss;
	ss << in.rdbuf();
	const string raw = ss.str();
	if (raw.empty()) {
		return false;
	}

	JsonObject root;
	if (!JsonObject::TryParse(winrt::to_hstring(raw), root)) {
		return false;
	}

	outChat.id = winrt::to_string(root.GetNamedString(L"id", L""));
	if (outChat.id.empty()) {
		const auto stem = filePath.stem().u8string();
		outChat.id.assign(stem.begin(), stem.end());
	}
	outChat.title = winrt::to_string(root.GetNamedString(L"title", L"Новый чат"));
	outChat.lastOpenedEpoch = static_cast<int64_t>(root.GetNamedNumber(L"lastOpened", 0.0));

	outChat.messages.clear();
	const JsonArray msgArray = root.GetNamedArray(L"messages", JsonArray{});
	for (const auto& item : msgArray) {
		if (item.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) {
			continue;
		}
		const JsonObject m = item.GetObject();
		StoredMessage msg;
		msg.model = winrt::to_string(m.GetNamedString(L"model", L""));
		msg.latency = winrt::to_string(m.GetNamedString(L"latency", L""));
		msg.text = winrt::to_string(m.GetNamedString(L"text", L""));

		const JsonArray imgs = m.GetNamedArray(L"images", JsonArray{});
		for (const auto& img : imgs) {
			if (img.ValueType() == winrt::Windows::Data::Json::JsonValueType::String) {
				msg.imageFiles.push_back(winrt::to_string(img.GetString()));
			}
		}
		outChat.messages.push_back(move(msg));
	}

	if (outChat.messages.size() > kMaxMessagesPerChat) {
		const size_t excess = outChat.messages.size() - kMaxMessagesPerChat;
		outChat.messages.erase(outChat.messages.begin(), outChat.messages.begin() + static_cast<ptrdiff_t>(excess));
	}
	return true;
}

void TrimToMaxChats(vector<ChatSession>& chats) {
	sort(chats.begin(), chats.end(), [](const ChatSession& a, const ChatSession& b) {
		return a.lastOpenedEpoch > b.lastOpenedEpoch;
	});

	if (chats.size() <= kMaxChats) {
		return;
	}

	error_code error;
	for (size_t i = kMaxChats; i < chats.size(); ++i) {
		const path p = GetChatFilePath(chats[i].id);
		if (!p.empty()) {
			filesystem::remove(p, error);
		}
		LogInfo("History", "Удалён лишний старый чат (>10): " + chats[i].title);
	}
	chats.resize(kMaxChats);
}

} // namespace

path GetImagesDirectory() {
	const path& dir = GetChatsDirectory();
	if (dir.empty()) {
		return {};
	}
	path imgs = dir / L"images";
	error_code error;
	filesystem::create_directories(imgs, error);
	return imgs;
}

vector<ChatSession> LoadAllChats() {
	LogInfo("History", "Загрузка истории чатов...");
	const path& dir = GetChatsDirectory();
	if (dir.empty()) {
		LogWarning("History", "Папка истории недоступна");
		return {};
	}

	vector<ChatSession> chats;
	const int64_t now = CurrentEpoch();
	error_code error;

	for (const auto& entry : filesystem::directory_iterator(dir, error)) {
		if (!entry.is_regular_file(error) || entry.path().extension() != L".json") {
			continue;
		}

		ChatSession session;
		if (!ReadChatJsonFromDisk(entry.path(), session)) {
			LogWarning("History", "Повреждённый файл чата пропущен");
			continue;
		}

		// Удаляем чаты, которые не открывали больше 7 дней.
		if (session.lastOpenedEpoch > 0 && (now - session.lastOpenedEpoch) > kMaxInactivitySeconds) {
			filesystem::remove(entry.path(), error);
			LogInfo("History", "Удалён неактивный чат (>7 дней): " + session.title);
			continue;
		}

		chats.push_back(move(session));
	}

	TrimToMaxChats(chats);
	CleanupUnusedImages(chats);

	LogInfo("History", "Загружено чатов: " + to_string(chats.size()));
	return chats;
}

void SaveChat(ChatSession& chat, vector<ChatSession>& allChats) {
	if (chat.id.empty()) {
		return;
	}

	chat.lastOpenedEpoch = CurrentEpoch();
	if (chat.title.empty() || chat.title == "Новый чат") {
		chat.title = MakeFallbackTitle(chat);
	}

	if (chat.messages.size() > kMaxMessagesPerChat) {
		const size_t excess = chat.messages.size() - kMaxMessagesPerChat;
		chat.messages.erase(chat.messages.begin(), chat.messages.begin() + static_cast<ptrdiff_t>(excess));
	}

	if (!WriteChatJsonToDisk(chat)) {
		LogError("History", "Не удалось сохранить чат: " + chat.id);
		return;
	}

	auto it = find_if(allChats.begin(), allChats.end(), [&](const ChatSession& s) {
		return s.id == chat.id;
	});
	if (it != allChats.end()) {
		*it = chat;
	} else {
		allChats.push_back(chat);
	}

	TrimToMaxChats(allChats);
	CleanupUnusedImages(allChats);
}

void DeleteChat(const string& chatId, vector<ChatSession>& allChats) {
	const path p = GetChatFilePath(chatId);
	error_code error;
	if (!p.empty()) {
		filesystem::remove(p, error);
	}

	erase_if(allChats, [&](const ChatSession& s) { return s.id == chatId; });
	CleanupUnusedImages(allChats);
	LogInfo("History", "Чат удалён: " + chatId);
}

ChatSession CreateNewChat() {
	static unsigned long long seq = 0;
	const int64_t now = CurrentEpoch();

	ChatSession chat;
	chat.id = "chat_" + to_string(now) + "_" + to_string(++seq);
	chat.title = "Новый чат";
	chat.lastOpenedEpoch = now;
	return chat;
}

string SaveImageBytes(const vector<uint8_t>& pngBytes) {
	if (pngBytes.empty()) {
		return {};
	}
	const path imgDir = GetImagesDirectory();
	if (imgDir.empty()) {
		return {};
	}

	static unsigned long long seq = 0;
	const string filename = "img_" + to_string(CurrentEpoch()) + "_" + to_string(++seq) + ".png";
	const path target = imgDir / winrt::to_hstring(filename).c_str();

	ofstream out(target, ios::binary | ios::trunc);
	if (!out.write(reinterpret_cast<const char*>(pngBytes.data()), static_cast<streamsize>(pngBytes.size()))) {
		LogError("History", "Не удалось сохранить скриншот в историю: " + filename);
		return {};
	}
	return filename;
}

string CopyImageFile(const path& sourcePath) {
	const path imgDir = GetImagesDirectory();
	if (imgDir.empty()) {
		return {};
	}

	const wstring ext = sourcePath.extension().wstring();
	const bool isImage = _wcsicmp(ext.c_str(), L".png") == 0 ||
	                     _wcsicmp(ext.c_str(), L".jpg") == 0 ||
	                     _wcsicmp(ext.c_str(), L".jpeg") == 0 ||
	                     _wcsicmp(ext.c_str(), L".webp") == 0;
	if (!isImage) {
		return {};
	}

	static unsigned long long seq = 0;
	const auto extUtf8 = sourcePath.extension().u8string();
	const string extStr(extUtf8.begin(), extUtf8.end());
	const string filename = "img_" + to_string(CurrentEpoch()) + "_" + to_string(++seq) + extStr;
	const path target = imgDir / winrt::to_hstring(filename).c_str();

	error_code error;
	if (!filesystem::copy_file(sourcePath, target, filesystem::copy_options::overwrite_existing, error)) {
		LogWarning("History", "Не удалось скопировать изображение в историю");
		return {};
	}
	return filename;
}

void CleanupUnusedImages(const vector<ChatSession>& allChats) {
	const path imgDir = GetImagesDirectory();
	if (imgDir.empty()) {
		return;
	}

	set<string> activeImages;
	for (const ChatSession& chat : allChats) {
		for (const StoredMessage& msg : chat.messages) {
			for (const string& img : msg.imageFiles) {
				activeImages.insert(img);
			}
		}
	}

	error_code error;
	size_t deleted = 0;
	for (const auto& entry : filesystem::directory_iterator(imgDir, error)) {
		if (!entry.is_regular_file(error)) {
			continue;
		}
		const auto nameUtf8 = entry.path().filename().u8string();
		const string name(nameUtf8.begin(), nameUtf8.end());
		if (!activeImages.contains(name)) {
			filesystem::remove(entry.path(), error);
			++deleted;
		}
	}
	if (deleted > 0) {
		LogInfo("History", "Очищено неиспользуемых картинок: " + to_string(deleted));
	}
}

string FormatLastOpened(int64_t epoch) {
	if (epoch <= 0) {
		return "";
	}
	const time_t t = static_cast<time_t>(epoch);
	const time_t now = time(nullptr);
	tm localMsg{};
	tm localNow{};
	localtime_s(&localMsg, &t);
	localtime_s(&localNow, &now);

	char buf[32]{};
	if (localMsg.tm_year == localNow.tm_year && localMsg.tm_yday == localNow.tm_yday) {
		snprintf(buf, sizeof(buf), "%02d:%02d", localMsg.tm_hour, localMsg.tm_min);
	} else {
		snprintf(buf, sizeof(buf), "%02d.%02d", localMsg.tm_mday, localMsg.tm_mon + 1);
	}
	return buf;
}

} // namespace ChatHistory
