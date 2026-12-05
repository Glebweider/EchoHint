#include "core/ChatClient.h"
#include "core/AppConfig.h"
#include "core/Log.h"
#include "platform/WinHttpClient.h"

#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace {
	using namespace Platform;
	using namespace winrt;
	using namespace std;
	using namespace AppConfig;
	using Windows::Data::Json::JsonArray;
	using Windows::Data::Json::JsonObject;
	using Windows::Data::Json::JsonValue;

	JsonObject SendJson(stop_token stop, bool local, const wchar_t* path, const string& token,
	                    const JsonObject& payload, bool gemini) {
		HttpRequestConfig config;
		config.useHttps = !local;
		config.host = local ? kOllamaHost : (gemini ? kGeminiHost : kDeepSeekHost);
		config.port = local ? kOllamaPort : 443;
		config.path = path;
		config.providerName = local ? "Ollama" : (gemini ? "Gemini" : "DeepSeek");
		config.bearerToken = local ? string{} : token;
		config.jsonBody = winrt::to_string(payload.Stringify());

		if (!local && config.bearerToken.empty()) {
			LogWarning("Chat", "Не задан API-ключ для " + config.providerName);
			throw runtime_error("Укажите API-ключ " + config.providerName + " в настройках.");
		}

		const string rawResponse = ExecuteHttpJsonRequest(config, stop);
		return JsonObject::Parse(to_hstring(rawResponse));
	}

	JsonObject BuildMessageJson(const wchar_t* role, const string& content) {
		JsonObject message;
		message.SetNamedValue(L"role", JsonValue::CreateStringValue(role));
		message.SetNamedValue(L"content", JsonValue::CreateStringValue(to_hstring(content)));
		return message;
	}

	bool IsImageExtension(const filesystem::path& path) {
		const wstring ext = path.extension().wstring();
		return _wcsicmp(ext.c_str(), L".png") == 0 ||
		       _wcsicmp(ext.c_str(), L".jpg") == 0 ||
		       _wcsicmp(ext.c_str(), L".jpeg") == 0 ||
		       _wcsicmp(ext.c_str(), L".webp") == 0;
	}

	const char* DetectImageMimeType(const vector<unsigned char>& image) {
		if (image.size() >= 2 && image[0] == 0xFF && image[1] == 0xD8)
			return "image/jpeg";
		if (image.size() >= 12 && memcmp(image.data() + 8, "WEBP", 4) == 0)
			return "image/webp";
		return "image/png";
	}

	void AttachFilesToRequest(ChatRequest& request) {
		size_t totalBytes = 0;
		for (const auto& path : request.files) {
			error_code error;
			const auto fileSize = filesystem::file_size(path, error);
			if (error || fileSize > 4 * 1024 * 1024 || (totalBytes += fileSize) > 12 * 1024 * 1024) {
				LogWarning("Chat", "Вложение недоступно или превышает лимит размера");
				throw runtime_error("Вложение недоступно или превышает лимит размера.");
			}

			ifstream file(path, ios::binary);
			vector<unsigned char> bytes(fileSize);
			if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<streamsize>(bytes.size()))) {
				LogError("Chat", "Ошибка чтения файла вложения");
				throw runtime_error("Ошибка чтения вложения.");
			}

			if (IsImageExtension(path)) {
				request.images.push_back(move(bytes));
				continue;
			}

			const bool hasNullByte = find(bytes.begin(), bytes.end(), 0) != bytes.end();
			const bool validUtf8 = bytes.empty() || MultiByteToWideChar(
				CP_UTF8, MB_ERR_INVALID_CHARS,
				reinterpret_cast<const char*>(bytes.data()),
				static_cast<int>(fileSize), nullptr, 0
			) != 0;

			if (hasNullByte || !validUtf8) {
				LogWarning("Chat", "Вложение не является корректным UTF-8 или изображением");
				throw runtime_error("Для контекста нужен текстовый файл UTF-8 или изображение.");
			}

			const auto filenameUtf8 = path.filename().u8string();
			request.question += "\n\n" + string(filenameUtf8.begin(), filenameUtf8.end()) +
			                    "\n" + string(bytes.begin(), bytes.end());
		}
	}
}

string RequestChatAnswer(ChatRequest request, stop_token stop) {
	using Clock = chrono::steady_clock;
	auto elapsedMs = [](Clock::time_point a, Clock::time_point b = Clock::now()) {
		return chrono::duration_cast<chrono::milliseconds>(b - a).count();
	};

	const auto tTotalStart = Clock::now();
	init_apartment();
	struct ApartmentGuard {
		~ApartmentGuard() { uninit_apartment(); }
	} apartment;

	if (request.gemini && request.model.find_first_not_of(' ') == string::npos) {
		LogWarning("Chat", "Не выбрана модель Gemini");
		throw runtime_error("Выберите модель Gemini в настройках.");
	}

	JsonObject payload;
	payload.SetNamedValue(L"model", JsonValue::CreateStringValue(to_hstring(request.model)));

	long long ollamaCheckMs = 0;
	bool localSupportsImages = false;
	if (request.local) {
		const auto tShow = Clock::now();
		const auto info = SendJson(stop, true, L"/api/show", {}, payload, false);
		ollamaCheckMs = elapsedMs(tShow);

		if (info.HasKey(L"remote_model") || info.HasKey(L"remote_host")) {
			LogWarning("Chat", "Выбрана удалённая модель Ollama вместо локальной: " + request.model);
			throw runtime_error("Выберите установленную локальную модель Ollama.");
		}
		for (const auto& capability : info.GetNamedArray(L"capabilities", JsonArray{})) {
			if (capability.GetString() == L"vision") {
				localSupportsImages = true;
			}
		}
	}

	const auto tPrepStart = Clock::now();
	AttachFilesToRequest(request);

	JsonArray messages;
	messages.Append(BuildMessageJson(L"system", request.instruction));

	// Добавляем компактный контекст предыдущих сообщений диалога (без старых картинок).
	for (const ChatHistoryTurn& turn : request.history) {
		const wchar_t* role = (turn.role == "assistant") ? L"assistant" : L"user";
		messages.Append(BuildMessageJson(role, turn.content));
	}

	JsonObject userMessage = BuildMessageJson(L"user", request.question);
	if (request.gemini && !request.images.empty()) {
		JsonArray parts;
		JsonObject textPart;
		textPart.SetNamedValue(L"type", JsonValue::CreateStringValue(L"text"));
		textPart.SetNamedValue(L"text", JsonValue::CreateStringValue(to_hstring(request.question)));
		parts.Append(textPart);

		for (const auto& image : request.images) {
			const string dataUrl = string("data:") + DetectImageMimeType(image) +
			                       ";base64," + EncodeBase64(image.data(), image.size());
			JsonObject imageUrl;
			imageUrl.SetNamedValue(L"url", JsonValue::CreateStringValue(to_hstring(dataUrl)));

			JsonObject imagePart;
			imagePart.SetNamedValue(L"type", JsonValue::CreateStringValue(L"image_url"));
			imagePart.SetNamedValue(L"image_url", imageUrl);
			parts.Append(imagePart);
		}
		userMessage.SetNamedValue(L"content", parts);
	} else if (!request.images.empty()) {
		if (!localSupportsImages) {
			LogWarning("Chat", "Локальная модель не поддерживает изображения: " + request.model);
			throw runtime_error("Для изображений выберите локальную модель с поддержкой зрения.");
		}
		JsonArray images;
		for (const auto& image : request.images) {
			images.Append(JsonValue::CreateStringValue(to_hstring(EncodeBase64(image.data(), image.size()))));
		}
		userMessage.SetNamedValue(L"images", images);
	}

	messages.Append(userMessage);
	payload.SetNamedValue(L"messages", messages);
	payload.SetNamedValue(L"stream", JsonValue::CreateBooleanValue(false));
	const long long prepMs = elapsedMs(tPrepStart);

	LogInfo("Chat", "Подготовка запроса (" + request.model + "): наш код=" + to_string(prepMs) +
	                " мс" + (ollamaCheckMs > 0 ? ", /api/show=" + to_string(ollamaCheckMs) + " мс" : "") +
	                ", контекст=" + to_string(request.history.size()) + " сообщ., картинок=" +
	                to_string(request.images.size()));

	const wchar_t* apiPath = request.local
		? L"/api/chat"
		: (request.gemini ? kGeminiPath : L"/chat/completions");

	const auto tNetStart = Clock::now();
	const JsonObject response = SendJson(stop, request.local, apiPath, request.token, payload, request.gemini);
	const long long netMs = elapsedMs(tNetStart);

	const auto tParseStart = Clock::now();
	const JsonObject messageObj = request.local
		? response.GetNamedObject(L"message")
		: response.GetNamedArray(L"choices").GetObjectAt(0).GetNamedObject(L"message");

	string answer = to_string(messageObj.GetNamedString(L"content"));
	const long long parseMs = elapsedMs(tParseStart);
	const long long totalMs = elapsedMs(tTotalStart);

	if (answer.empty()) {
		LogWarning("Chat", "Модель вернула пустой ответ");
		throw runtime_error("Модель вернула пустой ответ.");
	}

	LogInfo("Chat", "Готово (" + request.model + "): всего=" + to_string(totalMs) +
	                " мс (наш код: " + to_string(prepMs + parseMs) + " мс, сеть+ИИ: " + to_string(netMs) + " мс)");
	return answer;
}
