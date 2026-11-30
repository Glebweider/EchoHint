#include "ChatClient.h"
#include <algorithm>
#include <fstream>
#include <memory>
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include "core/AppConfig.h"

using namespace std;
using namespace winrt::Windows::Data::Json;


namespace {
	using Handle = unique_ptr<void, decltype(&WinHttpCloseHandle)>;

	JsonObject PostJson(bool local, const wchar_t* path, const string& token, const JsonObject& payload) {
		Handle session(WinHttpOpen(L"EchoHint",
									local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr,
									nullptr, 0), WinHttpCloseHandle);
		if (!session)
			throw runtime_error("Не удалось открыть соединение.");

		WinHttpSetTimeouts(session.get(), 10000, 10000, 30000, 120000);
		Handle connection(WinHttpConnect(session.get(), local ? AppConfig::kOllamaHost : AppConfig::kDeepSeekHost,
										local ? AppConfig::kOllamaPort : INTERNET_DEFAULT_HTTPS_PORT, 0),
						WinHttpCloseHandle);
		Handle request(
			connection
				? WinHttpOpenRequest(connection.get(), L"POST", path, nullptr, nullptr, nullptr,
									local ? 0 : WINHTTP_FLAG_SECURE)
				: nullptr, WinHttpCloseHandle);
		DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;

		if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)))
			throw runtime_error("Ошибка настройки HTTP.");

		wstring headers = L"Content-Type: application/json\r\n";
		if (!local) {
			if (token.empty() || token.find_first_of("\r\n") != string::npos)
				throw runtime_error("Укажите API-ключ DeepSeek в настройках.");
			headers += L"Authorization: Bearer " + wstring(winrt::to_hstring(token)) + L"\r\n";
		}

		string data = winrt::to_string(payload.Stringify());
		const DWORD size = static_cast<DWORD>(data.size());
		if (!WinHttpSendRequest(request.get(), headers.c_str(), -1, data.data(), size, size, 0) || !
			WinHttpReceiveResponse(request.get(), nullptr))
			throw runtime_error(local ? "Ollama не отвечает. Проверьте локальный сервер." : "DeepSeek не отвечает.");

		DWORD status = 0;
		DWORD length = sizeof(status);
		if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status,
								&length, nullptr) || status != 200)
			throw runtime_error((local ? "Ollama" : "DeepSeek") + string(" — HTTP ") + to_string(status) +
				(status == 404
					? ". Проверьте название модели."
					: status == 401
					? ". Проверьте ключ."
					: status == 402
					? ". Проверьте баланс."
					: ""));

		string response;
		char buffer[8192];
		DWORD read;
		do {
			if (!WinHttpReadData(request.get(), buffer, sizeof(buffer), &read))
				throw runtime_error("Не удалось прочитать ответ.");

			response.append(buffer, read);
			if (response.size() > 8 * 1024 * 1024)
				throw runtime_error("Слишком большой ответ модели.");
		} while (read);
		return JsonObject::Parse(winrt::to_hstring(response));
	}

	JsonObject Message(const wchar_t* role, const string& content) {
		JsonObject message;
		message.SetNamedValue(L"role", JsonValue::CreateStringValue(role));
		message.SetNamedValue(L"content", JsonValue::CreateStringValue(winrt::to_hstring(content)));
		return message;
	}

	string Base64(const vector<unsigned char>& bytes) {
		DWORD size = 0;
		constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
		if (bytes.empty() || !CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()), flags, nullptr,
													&size))
			throw runtime_error("Не удалось прочитать изображение.");

		string value(size, '\0');
		if (!CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()), flags, value.data(), &size))
			throw runtime_error("Не удалось закодировать изображение.");

		value.resize(size);
		return value;
	}
}

string RequestChatAnswer(ChatRequest request) {
	winrt::init_apartment();
	struct Apartment {
		~Apartment() { winrt::uninit_apartment(); }
	} apartment;

	JsonObject payload;
	payload.SetNamedValue(L"model", JsonValue::CreateStringValue(winrt::to_hstring(request.model)));

	bool supportsImages = false;
	if (request.local) {
		const auto info = PostJson(true, L"/api/show", {}, payload);
		if (info.HasKey(L"remote_model") || info.HasKey(L"remote_host"))
			throw runtime_error("Выберите установленную локальную модель Ollama.");

		for (const auto& capability : info.GetNamedArray(L"capabilities", JsonArray{})) {
			if (capability.GetString() == L"vision")
				supportsImages = true;
		}
	}

	size_t total = 0;
	for (const auto& path : request.files) {
		error_code error;
		const auto size = filesystem::file_size(path, error);
		if (error || size > 4 * 1024 * 1024 || (total += size) > 12 * 1024 * 1024)
			throw runtime_error("Вложение недоступно или превышает лимит размера.");

		ifstream file(path, ios::binary);
		vector<unsigned char> bytes(static_cast<size_t>(size));

		if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
			throw runtime_error("Ошибка чтения вложения.");

		const auto ext = path.extension().wstring();
		if (_wcsicmp(ext.c_str(), L".png") == 0 || _wcsicmp(ext.c_str(), L".jpg") == 0 ||
			_wcsicmp(ext.c_str(), L".jpeg") == 0 || _wcsicmp(ext.c_str(), L".webp") == 0) {
			request.images.push_back(move(bytes));
		} else {
			if (find(bytes.begin(), bytes.end(), 0) != bytes.end() ||
				(!bytes.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
														reinterpret_cast<const char*>(bytes.data()),
														static_cast<int>(size), nullptr, 0)))
				throw runtime_error("Для контекста нужен текстовый файл UTF-8 или изображение.");
			const auto name = path.filename().u8string();
			request.question += "\n\n" + string(name.begin(), name.end()) + "\n" + string(bytes.begin(), bytes.end());
		}
	}

	JsonArray messages;
	messages.Append(Message(L"system", request.instruction));
	auto user = Message(L"user", request.question);
	if (!request.images.empty()) {
		if (!supportsImages)
			throw runtime_error("Для изображений выберите локальную модель с поддержкой зрения.");

		JsonArray images;
		for (const auto& image : request.images) {
			images.Append(JsonValue::CreateStringValue(winrt::to_hstring(Base64(image))));
		}

		user.SetNamedValue(L"images", images);
	}
	messages.Append(user);
	payload.SetNamedValue(L"messages", messages);
	payload.SetNamedValue(L"stream", JsonValue::CreateBooleanValue(false));
	auto response = PostJson(request.local, request.local ? L"/api/chat" : L"/chat/completions", request.token,
							payload);
	auto result = request.local
					? response.GetNamedObject(L"message")
					: response.GetNamedArray(L"choices").GetObjectAt(0).GetNamedObject(L"message");
	
	string answer = winrt::to_string(result.GetNamedString(L"content"));
	if (answer.empty())
		throw runtime_error("Модель вернула пустой ответ.");
	
	return answer;
}
