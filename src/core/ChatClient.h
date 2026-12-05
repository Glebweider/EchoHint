#pragma once

#include "core/ChatHistory.h"
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>

using std::string, std::vector, std::filesystem::path, std::stop_token;

struct ChatRequest {
	bool gemini = false;
	bool local = true;
	string model;
	string token;
	string instruction;
	string question;
	vector<ChatHistoryTurn> history; // Компактный контекст последних сообщений (без старых картинок)
	vector<path> files;
	vector<vector<unsigned char>> images;
};

// Отправляет запрос в локальную Ollama или облачный API (Gemini / DeepSeek) и возвращает текст ответа.
string RequestChatAnswer(ChatRequest request, stop_token stop);
