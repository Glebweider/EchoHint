#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>


using std::string, std::wstring, std::optional, std::vector;

enum class AudioSourceType {
	Application,
	OutputDevice
};

struct AudioSource {
	AudioSourceType type = AudioSourceType::Application;
	string name; // Название для отображения в меню ImGui (UTF-8)
	uint32_t processId = 0; // PID процесса (для типа Application)
	wstring deviceId; // Системный ID устройства вывода (для типа OutputDevice)
};

struct AudioState {
	optional<AudioSource> selectedSource;
};

// Возвращает список запущенных приложений, у которых сейчас есть аудиосессия в Windows (WASAPI).
vector<AudioSource> GetRunningApplications();

// Возвращает список активных устройств вывода звука (наушники, динамики).
vector<AudioSource> GetOutputDevices();
