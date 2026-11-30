#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <optional>


enum class AudioSourceType {
	Application,
	OutputDevice
};

struct AudioSource {
	AudioSourceType type;
	std::string name; // Название для меню ImGui
	std::uint32_t processId = 0; // PID приложения
	std::wstring deviceId; // ID устройства вывода
};

struct AudioState {
	std::optional<AudioSource> selectedSource;
};

std::vector<AudioSource> GetRunningApplications();
std::vector<AudioSource> GetOutputDevices();
