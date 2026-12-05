#include "platform/WinUtils.h"
#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include "imgui.h"


namespace Platform {
	using Microsoft::WRL::ComPtr;
	using std::wstring, std::string, std::string_view, std::wstring_view, std::filesystem::path, std::vector;
	using ImGui::GetMainViewport;

	wstring Utf8ToWide(string_view text) {
		if (text.empty())
			return {};

		const int srcLen = static_cast<int>(text.size());
		const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), srcLen, nullptr, 0);
		if (needed <= 0)
			return {};

		wstring result(static_cast<size_t>(needed), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), srcLen, result.data(), needed);
		return result;
	}

	string WideToUtf8(wstring_view text) {
		if (text.empty())
			return {};

		const int srcLen = static_cast<int>(text.size());
		const int needed = WideCharToMultiByte(CP_UTF8, 0, text.data(), srcLen, nullptr, 0, nullptr, nullptr);
		if (needed <= 0)
			return {};

		string result(static_cast<size_t>(needed), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), srcLen, result.data(), needed, nullptr, nullptr);
		return result;
	}

	vector<path> OpenFilesDialog(const wchar_t* title) {
		// IFileOpenDialog — стандартный COM-интерфейс проводника Windows для выбора файлов.
		ComPtr<IFileOpenDialog> dialog;
		if (FAILED(
			CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf()))))
			return {};

		DWORD options = 0;
		if (FAILED(dialog->GetOptions(&options)) || FAILED(
			dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST)))
			return {};

		dialog->SetTitle(title);

		HWND owner = static_cast<HWND>(GetMainViewport()->PlatformHandleRaw);
		if (FAILED(dialog->Show(owner)))
			return {};

		ComPtr<IShellItemArray> items;
		DWORD count = 0;
		if (FAILED(dialog->GetResults(items.GetAddressOf())) || FAILED(items->GetCount(&count)))
			return {};

		vector<path> paths;
		paths.reserve(count);

		for (DWORD i = 0; i < count; ++i) {
			ComPtr<IShellItem> item;
			PWSTR rawPath = nullptr;
			if (FAILED(items->GetItemAt(i, item.GetAddressOf())) || FAILED(
				item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)))
				continue;

			paths.emplace_back(rawPath);
			CoTaskMemFree(rawPath);
		}

		return paths;
	}

	path SaveMarkdownDialog(const wchar_t* defaultFileName) {
		ComPtr<IFileSaveDialog> dialog;
		if (FAILED(
			CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf()))))
			return {};

		const COMDLG_FILTERSPEC formats[] = {{L"Markdown", L"*.md"}};
		dialog->SetFileTypes(1, formats);
		dialog->SetDefaultExtension(L"md");
		dialog->SetFileName(defaultFileName);
		dialog->SetOptions(FOS_OVERWRITEPROMPT | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);

		HWND owner = static_cast<HWND>(GetMainViewport()->PlatformHandleRaw);
		if (FAILED(dialog->Show(owner)))
			return {};

		ComPtr<IShellItem> item;
		PWSTR rawPath = nullptr;
		if (FAILED(dialog->GetResult(item.GetAddressOf())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)))
			return {};

		path result(rawPath);
		CoTaskMemFree(rawPath);
		return result;
	}
}
