#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct ChatHistoryTurn {
	std::string role;    // "user" или "assistant"
	std::string content; // текст сообщения
};

struct StoredMessage {
	std::string model;                  // "Вы" или ID модели
	std::string latency;                // "", "Ошибка", "Остановлен"
	std::string text;                   // текст сообщения
	std::vector<std::string> imageFiles; // имена файлов в папке chats/images
};

struct ChatSession {
	std::string id;
	std::string title;                  // название чата (из первого вопроса или "Новый чат")
	std::int64_t lastOpenedEpoch = 0;   // время последнего открытия/активности (Unix seconds)
	std::vector<StoredMessage> messages;
};

namespace ChatHistory {

inline constexpr size_t kMaxChats = 10;
inline constexpr size_t kMaxMessagesPerChat = 50;
inline constexpr std::int64_t kMaxInactivitySeconds = 7LL * 24 * 60 * 60; // 7 дней

// Возвращает путь к папке с картинками истории (%LOCALAPPDATA%\EchoHint\chats\images).
std::filesystem::path GetImagesDirectory();

// Загружает все чаты с диска, удаляя те, что не открывались > 7 дней,
// ограничивает общее число до 10 и удаляет неиспользуемые картинки.
std::vector<ChatSession> LoadAllChats();

// Сохраняет один чат на диск (обрезая до 50 сообщений) и обновляет список,
// при необходимости удаляя старые чаты (> 10) и лишние картинки.
void SaveChat(ChatSession& chat, std::vector<ChatSession>& allChats);

// Удаляет чат с диска и чистит неиспользуемые картинки.
void DeleteChat(const std::string& chatId, std::vector<ChatSession>& allChats);

// Создаёт новый пустой чат с уникальным ID и текущим временем.
ChatSession CreateNewChat();

// Сохраняет PNG-байты (скриншот) в папку истории и возвращает имя файла.
std::string SaveImageBytes(const std::vector<uint8_t>& pngBytes);

// Копирует файл картинки с диска в папку истории и возвращает имя файла.
std::string CopyImageFile(const std::filesystem::path& sourcePath);

// Удаляет из chats/images/ файлы, на которые не ссылается ни один из переданных чатов.
void CleanupUnusedImages(const std::vector<ChatSession>& allChats);

// Форматирует Unix-время в короткую строку (например, "Сегодня 02:40" или "01.12 18:15").
std::string FormatLastOpened(std::int64_t epoch);

} // namespace ChatHistory
