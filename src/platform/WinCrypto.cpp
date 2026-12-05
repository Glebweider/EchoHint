#include "platform/WinCrypto.h"
#include <windows.h>
#include <dpapi.h>
#include <vector>

namespace Platform {
	using std::string, std::string_view, std::vector;

	string ProtectStringHex(string_view plainText) {
		if (plainText.empty())
			return {};

		DATA_BLOB input{};
		input.cbData = static_cast<DWORD>(plainText.size());
		input.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plainText.data()));

		DATA_BLOB output{};
		if (!CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
			return {};

		constexpr char kHexDigits[] = "0123456789ABCDEF";
		string hex;
		hex.reserve(output.cbData * 2);

		for (DWORD i = 0; i < output.cbData; ++i) {
			const BYTE byte = output.pbData[i];
			hex.push_back(kHexDigits[byte >> 4]);
			hex.push_back(kHexDigits[byte & 0x0F]);
		}

		LocalFree(output.pbData);
		return hex;
	}

	string UnprotectStringHex(string_view hexCipher) {
		if (hexCipher.empty() || (hexCipher.size() % 2 != 0))
			return {};

		auto hexToNibble = [](char ch) -> int {
			if (ch >= '0' && ch <= '9') return ch - '0';
			if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
			if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
			return -1;
		};

		vector<BYTE> encryptedBytes(hexCipher.size() / 2);
		for (size_t i = 0; i < encryptedBytes.size(); ++i) {
			const int high = hexToNibble(hexCipher[i * 2]);
			const int low = hexToNibble(hexCipher[i * 2 + 1]);
			if (high < 0 || low < 0)
				return {};

			encryptedBytes[i] = static_cast<BYTE>((high << 4) | low);
		}

		DATA_BLOB input{};
		input.cbData = static_cast<DWORD>(encryptedBytes.size());
		input.pbData = encryptedBytes.data();

		DATA_BLOB output{};
		if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
			return {};

		string plainText(reinterpret_cast<const char*>(output.pbData), output.cbData);
		LocalFree(output.pbData);
		return plainText;
	}
}
