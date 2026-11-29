#include "AudioSources.h"
#include <algorithm>
#include <windows.h>
#include <tlhelp32.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <string_view>
#include <audiopolicy.h>
#include <map>
#include <cwchar>

using Microsoft::WRL::ComPtr;
using std::sort;
using std::string;
using std::to_string;
using std::vector;
using std::wstring;


// Windows отдаёт названия в UTF-16, а ImGui нужно ебучий UTF-8
static string ToUtf8(std::wstring_view text) {
	if (text.empty())
		return {};

	const int length = static_cast<int>(text.size());
	const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);

	if (bytes <= 0)
		return {};

	string result(bytes, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), bytes, nullptr, nullptr);
	return result;
}

// Для каждого PID запоминаем, есть ли у него активная аудиосессия.
static std::map<DWORD, bool> ReadAudioProcessIds() {
	std::map<DWORD, bool> audioProcesses;

	ComPtr<IMMDeviceEnumerator> enumerator;
	HRESULT result = CoCreateInstance(
		__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
		IID_PPV_ARGS(enumerator.GetAddressOf())
	);
	if (FAILED(result)) return audioProcesses;

	// Проверяем все подключённые выходы: приложение может играть
	// в наушниках, даже если устройством по умолчанию выбраны динамики.
	ComPtr<IMMDeviceCollection> outputs;
	result = enumerator->EnumAudioEndpoints(
		eRender, DEVICE_STATE_ACTIVE, outputs.GetAddressOf()
	);
	if (FAILED(result)) return audioProcesses;

	UINT outputCount = 0;
	if (FAILED(outputs->GetCount(&outputCount))) return audioProcesses;

	for (UINT i = 0; i < outputCount; ++i) {
		ComPtr<IMMDevice> device;
		if (FAILED(outputs->Item(i, device.GetAddressOf()))) continue;

		ComPtr<IAudioSessionManager2> manager;
		result = device->Activate(
			__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
			reinterpret_cast<void**>(manager.GetAddressOf())
		);
		if (FAILED(result)) continue;

		ComPtr<IAudioSessionEnumerator> sessions;
		if (FAILED(manager->GetSessionEnumerator(sessions.GetAddressOf()))) continue;

		int sessionCount = 0;
		if (FAILED(sessions->GetCount(&sessionCount))) continue;

		for (int j = 0; j < sessionCount; ++j) {
			ComPtr<IAudioSessionControl> session;
			if (FAILED(sessions->GetSession(j, session.GetAddressOf()))) continue;

			AudioSessionState state{};
			if (FAILED(session->GetState(&state)) || state == AudioSessionStateExpired)
				continue;

			ComPtr<IAudioSessionControl2> info;
			if (FAILED(session.As(&info))) continue;
			if (info->IsSystemSoundsSession() == S_OK) continue;

			DWORD pid = 0;
			if (info->GetProcessId(&pid) != S_OK || pid == 0) continue;

			// У процесса бывает несколько сессий. Достаточно одной активной.
			bool& active = audioProcesses[pid];
			if (state == AudioSessionStateActive) active = true;
		}
	}

	return audioProcesses;
}

std::vector<AudioSource> GetRunningApplications() {
	const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	if (FAILED(result) && result != RPC_E_CHANGED_MODE)
		return {};

	const auto audioProcesses = ReadAudioProcessIds();
	if (SUCCEEDED(result))
		CoUninitialize();

	if (audioProcesses.empty())
		return {};

	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return {};

	const auto compareNames = [](const std::wstring& a, const std::wstring& b) {
		return _wcsicmp(a.c_str(), b.c_str()) < 0;
	};

	std::map<wstring, DWORD, decltype(compareNames)> appsByName(compareNames);

	PROCESSENTRY32W process{};
	process.dwSize = sizeof(process);

	if (Process32FirstW(snapshot, &process)) {
		do {
			const DWORD pid = process.th32ProcessID;
			const auto audio = audioProcesses.find(pid);
			if (audio == audioProcesses.end())
				continue;

			auto [app, added] = appsByName.try_emplace(process.szExeFile, pid);
			if (added)
				continue;

			// Если два процесса называются одинаково, выбираем активный
			// При одинаковом состоянии сохраняем меньший PID для стабильности списка
			const DWORD previousPid = app->second;
			const bool previousActive = audioProcesses.at(previousPid);
			const bool active = audio->second;

			if ((active && !previousActive) ||
				(active == previousActive && pid < previousPid)) {
				app->second = pid;
			}
		} while (Process32NextW(snapshot, &process));
	}

	CloseHandle(snapshot);

	vector<AudioSource> applications;
	for (const auto& [name, pid] : appsByName) {
		applications.push_back({AudioSourceType::Application, ToUtf8(name), pid, {}});
	}

	return applications;
}

// Вызывается, когда COM уже инициализирован на текущем потоке (Гандон только попробуй сломать)
static vector<AudioSource> ReadOutputDevices() {
	vector<AudioSource> devices;

	ComPtr<IMMDeviceEnumerator> enumerator;
	HRESULT result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
									IID_PPV_ARGS(enumerator.GetAddressOf()));
	if (FAILED(result))
		return devices;

	ComPtr<IMMDeviceCollection> collection;
	result = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, collection.GetAddressOf());
	if (FAILED(result))
		return devices;

	UINT count = 0;
	if (FAILED(collection->GetCount(&count)))
		return devices;

	for (UINT i = 0; i < count; ++i) {
		ComPtr<IMMDevice> device;
		if (FAILED(collection->Item(i, device.GetAddressOf())))
			continue;

		LPWSTR rawId = nullptr;
		if (FAILED(device->GetId(&rawId)))
			continue;

		wstring deviceId = rawId;
		CoTaskMemFree(rawId);

		string name = "Устройство вывода " + to_string(i + 1);
		ComPtr<IPropertyStore> properties;
		if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, properties.GetAddressOf()))) {
			PROPVARIANT value{};
			if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value))
				&& value.vt == VT_LPWSTR && value.pwszVal) {
				name = ToUtf8(value.pwszVal);
			}

			PropVariantClear(&value);
		}

		devices.push_back({AudioSourceType::OutputDevice, name, 0, deviceId});
	}

	return devices;
}

vector<AudioSource> GetOutputDevices() {
	const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	// RPC_E_CHANGED_MODE означает, что поток уже использует другой режим COM.
	if (FAILED(result) && result != RPC_E_CHANGED_MODE)
		return {};

	auto devices = ReadOutputDevices();
	if (SUCCEEDED(result))
		CoUninitialize();

	return devices;
}
