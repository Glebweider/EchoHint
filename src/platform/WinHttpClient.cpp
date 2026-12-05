#include "platform/WinHttpClient.h"
#include "core/Log.h"

#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <winrt/base.h>
#include <chrono>
#include <fstream>
#include <functional>
#include <memory>
#include <stdexcept>

namespace Platform {
	namespace {
		using namespace std;
		using Clock = chrono::steady_clock;
		using HttpHandle = unique_ptr<void, decltype(&WinHttpCloseHandle)>;
		using winrt::handle, winrt::to_hstring;

		long long ElapsedMs(Clock::time_point from, Clock::time_point to = Clock::now()) {
			return chrono::duration_cast<chrono::milliseconds>(to - from).count();
		}

		class AsyncTransfer {
		public:
			AsyncTransfer(HttpHandle& handle, stop_token stop)
				: requestHandle_(handle),
				  cancelCallback_(stop, [this] { SetEvent(cancelledEvent_.get()); }) {
				DWORD_PTR ctx = ContextPtr();
				constexpr DWORD kFlags = WINHTTP_CALLBACK_FLAG_SENDREQUEST_COMPLETE |
					WINHTTP_CALLBACK_FLAG_HEADERS_AVAILABLE |
					WINHTTP_CALLBACK_FLAG_READ_COMPLETE |
					WINHTTP_CALLBACK_FLAG_REQUEST_ERROR |
					WINHTTP_CALLBACK_FLAG_HANDLES;

				if (!readyEvent_ || !closedEvent_ || !cancelledEvent_ ||
					!WinHttpSetOption(handle.get(), WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof(ctx)) ||
					WinHttpSetStatusCallback(handle.get(), OnStatusCallback, kFlags, 0) ==
					WINHTTP_INVALID_STATUS_CALLBACK) {
					LogError("HTTP", "Не удалось настроить асинхронные колбэки WinHTTP");
					throw runtime_error("Ошибка настройки сетевого соединения.");
				}
			}

			~AsyncTransfer() {
				requestHandle_.reset();
				WaitForSingleObject(closedEvent_.get(), INFINITE);
			}

			DWORD_PTR ContextPtr() const {
				return reinterpret_cast<DWORD_PTR>(this);
			}

			DWORD LastBytesRead() const {
				return bytesTransferred_;
			}

			void Wait(BOOL asyncStarted) {
				DWORD errorCode = asyncStarted ? 0 : GetLastError();
				if (asyncStarted) {
					const HANDLE events[] = {cancelledEvent_.get(), readyEvent_.get()};
					const DWORD waitResult = WaitForMultipleObjects(2, events, FALSE, INFINITE);
					if (waitResult != WAIT_OBJECT_0 + 1) {
						LogInfo("HTTP", "Запрос прерван по stop_token");
						throw runtime_error("Запрос остановлен.");
					}
					errorCode = asyncError_;
				}

				if (errorCode != 0) {
					LogError("HTTP", "Ошибка транспорта Windows: " + to_string(errorCode));
					throw runtime_error("Ошибка соединения Windows " + to_string(errorCode));
				}
			}

		private:
			static void CALLBACK OnStatusCallback(HINTERNET, DWORD_PTR context, DWORD status, void* info, DWORD size) {
				if (!context)
					return;

				auto& self = *reinterpret_cast<AsyncTransfer*>(context);
				if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
					SetEvent(self.closedEvent_.get());
					return;
				}

				self.asyncError_ = (status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
					? static_cast<WINHTTP_ASYNC_RESULT*>(info)->dwError
					: 0;
				self.bytesTransferred_ = size;
				SetEvent(self.readyEvent_.get());
			}

			HttpHandle& requestHandle_;
			handle readyEvent_{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
			handle closedEvent_{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
			handle cancelledEvent_{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
			stop_callback<function<void()>> cancelCallback_;
			DWORD asyncError_ = 0;
			DWORD bytesTransferred_ = 0;
		};

		string FormatHttpStatusError(const string& provider, DWORD status) {
			string msg = provider + " — HTTP " + to_string(status);
			switch (status) {
				case 401: return msg + ". Проверьте ключ.";
				case 402: return msg + ". Проверьте баланс.";
				case 404: return msg + ". Проверьте название модели.";
				case 429: return msg + ". Достигнут лимит запросов или квоты.";
				case 503:
					return msg + (provider == "Gemini"
						? ". Модель временно недоступна, возможна перегрузка. Повторите позже."
						: ". Сервис временно недоступен. Повторите запрос позже.");
				default: return msg;
			}
		}
	}

	string ExecuteHttpJsonRequest(const HttpRequestConfig& config, stop_token stop) {
		const auto tStart = Clock::now();

		const DWORD proxyType = config.useHttps ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY;
		HttpHandle session(WinHttpOpen(L"EchoHint", proxyType, nullptr, nullptr, WINHTTP_FLAG_ASYNC),
		                   WinHttpCloseHandle);
		if (!session) {
			LogError("HTTP", "Не удалось открыть WinHTTP сессию (" + config.providerName + ")");
			throw runtime_error("Не удалось открыть соединение.");
		}

		WinHttpSetTimeouts(session.get(), 10000, 10000, 120000, 180000);

		HttpHandle connection(
			WinHttpConnect(session.get(), config.host.c_str(), config.port, 0),
			WinHttpCloseHandle
		);

		const wchar_t* verb = config.jsonBody.empty() ? L"GET" : L"POST";
		const DWORD requestFlags = config.useHttps ? WINHTTP_FLAG_SECURE : 0;
		HttpHandle request(
			connection
				? WinHttpOpenRequest(connection.get(), verb, config.path.c_str(), nullptr, nullptr, nullptr, requestFlags)
				: nullptr,
			WinHttpCloseHandle
		);

		DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
		if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy,
		                                  sizeof(redirectPolicy))) {
			LogError("HTTP", "Ошибка создания HTTP-запроса (" + config.providerName + ")");
			throw runtime_error("Ошибка настройки HTTP.");
		}

		wstring headers = L"Content-Type: application/json\r\n";
		if (!config.bearerToken.empty()) {
			if (config.bearerToken.find_first_of("\r\n") != string::npos) {
				LogWarning("HTTP", "Некорректный формат API-ключа для " + config.providerName);
				throw runtime_error("Укажите корректный API-ключ " + config.providerName + " в настройках.");
			}
			headers += L"Authorization: Bearer " + wstring(to_hstring(config.bearerToken)) + L"\r\n";
		}

		AsyncTransfer transfer(request, stop);

		string bodyCopy = config.jsonBody;
		const DWORD bodySize = static_cast<DWORD>(bodyCopy.size());

		LogInfo("HTTP", config.providerName + " -> отправка " + winrt::to_string(config.path) +
		                " (" + to_string(bodySize) + " байт)");

		// 1. Отправка запроса (включая TLS-рукопожатие и передачу тела).
		const auto tSendStart = Clock::now();
		transfer.Wait(WinHttpSendRequest(
			request.get(), headers.c_str(), static_cast<DWORD>(-1),
			bodyCopy.empty() ? nullptr : bodyCopy.data(), bodySize, bodySize,
			transfer.ContextPtr()
		));
		const auto tSendEnd = Clock::now();

		// 2. Ожидание ответа от модели (TTFB — время генерации на сервере).
		transfer.Wait(WinHttpReceiveResponse(request.get(), nullptr));
		const auto tResponseHeaders = Clock::now();

		DWORD status = 0;
		DWORD statusLen = sizeof(status);
		if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		                         nullptr, &status, &statusLen, nullptr) || status != 200) {
			LogError("HTTP", config.providerName + " вернул HTTP " + to_string(status) +
			                 " за " + to_string(ElapsedMs(tStart)) + " мс");
			throw runtime_error(FormatHttpStatusError(config.providerName, status));
		}

		// 3. Чтение тела ответа по сети.
		string response;
		char buffer[8192];
		DWORD bytesRead = 0;
		size_t chunks = 0;

		do {
			transfer.Wait(WinHttpReadData(request.get(), buffer, sizeof(buffer), nullptr));
			bytesRead = transfer.LastBytesRead();
			if (bytesRead > 0) {
				++chunks;
				response.append(buffer, bytesRead);
			}
			if (response.size() > 8 * 1024 * 1024) {
				LogError("HTTP", "Ответ превысил лимит 8 МБ (" + config.providerName + ")");
				throw runtime_error("Слишком большой ответ модели.");
			}
		} while (bytesRead > 0);

		const auto tEnd = Clock::now();
		const long long sendMs = ElapsedMs(tSendStart, tSendEnd);
		const long long modelWaitMs = ElapsedMs(tSendEnd, tResponseHeaders);
		const long long readMs = ElapsedMs(tResponseHeaders, tEnd);
		const long long totalMs = ElapsedMs(tStart, tEnd);

		LogInfo("HTTP", config.providerName + " <- 200 OK | всего " + to_string(totalMs) + " мс" +
		                " (отправка: " + to_string(sendMs) + " мс, ответ модели: " + to_string(modelWaitMs) +
		                " мс, чтение: " + to_string(readMs) + " мс | " + to_string(response.size()) +
		                " байт, чанков: " + to_string(chunks) + ")");
		return response;
	}


	bool DownloadFileWithProgress(
		const wstring& url,
		const filesystem::path& destPath,
		stop_token stop,
		function<void(uint64_t downloaded, uint64_t total)> onProgress
	) {
		URL_COMPONENTS parts{};
		parts.dwStructSize = sizeof(parts);
		parts.dwHostNameLength = static_cast<DWORD>(-1);
		parts.dwUrlPathLength = static_cast<DWORD>(-1);
		parts.dwExtraInfoLength = static_cast<DWORD>(-1);

		if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts)) {
			LogError("HTTP", "Некорректный URL для скачивания файла");
			return false;
		}

		const wstring host(parts.lpszHostName, parts.dwHostNameLength);
		wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
		if (parts.dwExtraInfoLength > 0 && parts.lpszExtraInfo) {
			path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
		}
		const bool isHttps = (parts.nScheme == INTERNET_SCHEME_HTTPS);

		HttpHandle session(WinHttpOpen(L"EchoHint", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0),
		                   WinHttpCloseHandle);
		if (!session) {
			return false;
		}
		WinHttpSetTimeouts(session.get(), 15000, 15000, 30000, 60000);

		HttpHandle connection(WinHttpConnect(session.get(), host.c_str(), parts.nPort, 0), WinHttpCloseHandle);
		if (!connection) {
			return false;
		}

		HttpHandle request(
			WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr, nullptr, nullptr,
			                   isHttps ? WINHTTP_FLAG_SECURE : 0),
			WinHttpCloseHandle
		);
		if (!request) {
			return false;
		}

		// Разрешаем редиректы (Hugging Face перенаправляет .bin файлы на CDN).
		DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
		WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

		if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
		    !WinHttpReceiveResponse(request.get(), nullptr)) {
			LogError("HTTP", "Ошибка соединения при скачивании модели");
			return false;
		}

		DWORD status = 0;
		DWORD statusLen = sizeof(status);
		if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		                         nullptr, &status, &statusLen, nullptr) || status != 200) {
			LogError("HTTP", "Ошибка скачивания файла, HTTP " + to_string(status));
			return false;
		}

		wchar_t lenBuf[64]{};
		DWORD lenBufBytes = sizeof(lenBuf);
		uint64_t totalBytes = 0;
		if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH, nullptr, lenBuf, &lenBufBytes, nullptr)) {
			totalBytes = _wcstoui64(lenBuf, nullptr, 10);
		}

		error_code ec;
		filesystem::create_directories(destPath.parent_path(), ec);
		filesystem::path tempPath = destPath;
		tempPath += L".tmp";

		ofstream out(tempPath, ios::binary | ios::trunc);
		if (!out) {
			LogError("HTTP", "Не удалось создать временный файл для скачивания");
			return false;
		}

		char buffer[65536];
		DWORD bytesAvailable = 0;
		uint64_t downloaded = 0;

		while (!stop.stop_requested()) {
			bytesAvailable = 0;
			if (!WinHttpQueryDataAvailable(request.get(), &bytesAvailable)) {
				out.close();
				DeleteFileW(tempPath.c_str());
				return false;
			}
			if (bytesAvailable == 0) {
				break;
			}

			const DWORD toRead = min<DWORD>(bytesAvailable, sizeof(buffer));
			DWORD bytesRead = 0;
			if (!WinHttpReadData(request.get(), buffer, toRead, &bytesRead)) {
				out.close();
				DeleteFileW(tempPath.c_str());
				return false;
			}
			if (bytesRead == 0) {
				break;
			}

			out.write(buffer, bytesRead);
			downloaded += bytesRead;
			if (onProgress) {
				onProgress(downloaded, totalBytes);
			}
		}

		out.close();
		if (stop.stop_requested() || !out) {
			DeleteFileW(tempPath.c_str());
			return false;
		}

		if (MoveFileExW(tempPath.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
			LogInfo("HTTP", "Файл скачан: " + to_string(downloaded) + " байт");
			return true;
		}

		DeleteFileW(tempPath.c_str());
		return false;
	}

	string EncodeBase64(const unsigned char* data, size_t size) {
		if (!data || size == 0) {
			LogError("HTTP", "Пустой буфер изображения для Base64");
			throw runtime_error("Не удалось прочитать изображение.");
		}

		DWORD outLen = 0;
		constexpr DWORD kFlags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
		if (!CryptBinaryToStringA(data, static_cast<DWORD>(size), kFlags, nullptr, &outLen)) {
			LogError("HTTP", "Ошибка расчёта длины Base64");
			throw runtime_error("Не удалось прочитать изображение.");
		}

		string encoded(outLen, '\0');
		if (!CryptBinaryToStringA(data, static_cast<DWORD>(size), kFlags, encoded.data(), &outLen)) {
			LogError("HTTP", "Ошибка кодирования Base64");
			throw runtime_error("Не удалось закодировать изображение.");
		}

		encoded.resize(outLen);
		return encoded;
	}
}
