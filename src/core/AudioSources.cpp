#include "core/AudioSources.h"
#include "core/Log.h"
#include "platform/WinUtils.h"
#include <windows.h>
#include <tlhelp32.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <cwchar>
#include <map>


namespace {
	using Platform::WideToUtf8;
	using Microsoft::WRL::ComPtr;
	using std::map, std::vector, std::string, std::to_string, std::wstring;


	// RAII-обёртка для инициализации COM на текущем потоке.
	struct ComScope {
		HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		bool ok() const { return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE; }

		~ComScope() {
			if (SUCCEEDED(hr))
				CoUninitialize();
		}
	};

	// Собирает таблицу: PID процесса -> активна ли у него аудиосессия прямо сейчас.
	map<DWORD, bool> ReadAudioProcessIds() {
		map<DWORD, bool> audioProcesses;

		ComPtr<IMMDeviceEnumerator> enumerator;
		if (FAILED(
			CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(enumerator.GetAddressOf())
			)))
			return audioProcesses;

		// Перебираем все активные выходы (приложение может играть в наушниках, даже если по умолчанию стоят динамики).
		ComPtr<IMMDeviceCollection> outputs;
		if (FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, outputs.GetAddressOf())))
			return audioProcesses;

		UINT outputCount = 0;
		if (FAILED(outputs->GetCount(&outputCount)))
			return audioProcesses;

		for (UINT i = 0; i < outputCount; ++i) {
			ComPtr<IMMDevice> device;
			if (FAILED(outputs->Item(i, device.GetAddressOf())))
				continue;

			ComPtr<IAudioSessionManager2> manager;
			if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
				reinterpret_cast<void**>(manager.GetAddressOf())))) {
				continue;
			}

			ComPtr<IAudioSessionEnumerator> sessions;
			if (FAILED(manager->GetSessionEnumerator(sessions.GetAddressOf())))
				continue;

			int sessionCount = 0;
			if (FAILED(sessions->GetCount(&sessionCount)))
				continue;

			for (int j = 0; j < sessionCount; ++j) {
				ComPtr<IAudioSessionControl> session;
				if (FAILED(sessions->GetSession(j, session.GetAddressOf())))
					continue;

				AudioSessionState state{};
				if (FAILED(session->GetState(&state)) || state == AudioSessionStateExpired)
					continue;

				ComPtr<IAudioSessionControl2> info;
				if (FAILED(session.As(&info)) || info->IsSystemSoundsSession() == S_OK)
					continue;

				DWORD pid = 0;
				if (info->GetProcessId(&pid) != S_OK || pid == 0 || pid == GetCurrentProcessId())
					continue;

				// У одного процесса может быть несколько аудиосессий; достаточно хотя бы одной активной
				bool& active = audioProcesses[pid];
				if (state == AudioSessionStateActive)
					active = true;
			}
		}

		return audioProcesses;
	}

	vector<AudioSource> ReadOutputDevices() {
		vector<AudioSource> devices;

		ComPtr<IMMDeviceEnumerator> enumerator;
		if (FAILED(
			CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(enumerator.GetAddressOf())
			)))
			return devices;

		ComPtr<IMMDeviceCollection> collection;
		if (FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, collection.GetAddressOf())))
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
				if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR && value.
					pwszVal)
					name = WideToUtf8(value.pwszVal);

				PropVariantClear(&value);
			}

			devices.push_back({AudioSourceType::OutputDevice, move(name), 0, move(deviceId)});
		}

		return devices;
	}
}

vector<AudioSource> GetRunningApplications() {
	LogInfo("Audio", "Получаем список всех запущенных приложений");
	ComScope com;
	if (!com.ok())
		return {};

	const auto audioProcesses = ReadAudioProcessIds();
	if (audioProcesses.empty())
		return {};

	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return {};

	const auto compareCaseInsensitive = [](const wstring& a, const wstring& b) {
		return _wcsicmp(a.c_str(), b.c_str()) < 0;
	};
	map<wstring, DWORD, decltype(compareCaseInsensitive)> appsByName(compareCaseInsensitive);

	PROCESSENTRY32W process{};
	process.dwSize = sizeof(process);

	if (Process32FirstW(snapshot, &process)) {
		do {
			const DWORD pid = process.th32ProcessID;
			const auto it = audioProcesses.find(pid);
			if (it == audioProcesses.end())
				continue;

			auto [entry, inserted] = appsByName.try_emplace(process.szExeFile, pid);
			if (inserted)
				continue;

			// Если запущено несколько одноимённых процессов (например, chrome.exe),
			// предпочитаем тот, у которого звук играет прямо сейчас, иначе берём меньший PID.
			const DWORD prevPid = entry->second;
			const bool prevActive = audioProcesses.at(prevPid);
			const bool nowActive = it->second;
			if ((nowActive && !prevActive) || (nowActive == prevActive && pid < prevPid))
				entry->second = pid;
		} while (Process32NextW(snapshot, &process));
	}

	CloseHandle(snapshot);

	vector<AudioSource> applications;
	applications.reserve(appsByName.size());
	for (const auto& [exeName, pid] : appsByName) {
		applications.push_back({AudioSourceType::Application, WideToUtf8(exeName), pid, {}});
	}

	return applications;
}

vector<AudioSource> GetOutputDevices() {
	LogInfo("Audio", "Получаем список всех устройств что могут выводить звук");
	ComScope com;
	if (!com.ok())
		return {};

	return ReadOutputDevices();
}
