#pragma once

#include <string>
#include <string_view>

namespace Platform {
	using std::string, std::string_view;
	// Шифрует строку с помощью Windows DPAPI (ключ привязан к текущему пользователю Windows)
	// и возвращает результат в виде hex-строки для сохранения в settings.ini.
	string ProtectStringHex(string_view plainText);

	// Расшифровывает hex-строку, зашифрованную через ProtectStringHex.
	string UnprotectStringHex(string_view hexCipher);
}
