#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>

namespace Platform {

struct HttpRequestConfig {
	bool useHttps = true;
	std::wstring host;
	unsigned short port = 443;
	std::wstring path;
	std::string providerName;  // Для понятных сообщений об ошибках (например, "Gemini", "Ollama")
	std::string bearerToken;   // Пустая строка, если авторизация не нужна
	std::string jsonBody;      // Если пусто — отправляется GET, иначе POST
};

// Выполняет HTTP/HTTPS запрос через WinHTTP с поддержкой мгновенной отмены через std::stop_token.
std::string ExecuteHttpJsonRequest(const HttpRequestConfig& config, std::stop_token stop);

// Скачивает файл по HTTPS (с поддержкой 302 редиректов, например с Hugging Face) потоково на диск в .tmp,
// вызывая onProgress(downloadedBytes, totalBytes). При успехе переименовывает .tmp -> destPath.
bool DownloadFileWithProgress(
	const std::wstring& url,
	const std::filesystem::path& destPath,
	std::stop_token stop,
	std::function<void(std::uint64_t downloaded, std::uint64_t total)> onProgress
);

// Кодирует бинарный буфер (например, PNG/JPEG) в Base64-строку.
std::string EncodeBase64(const unsigned char* data, size_t size);

} // namespace Platform
