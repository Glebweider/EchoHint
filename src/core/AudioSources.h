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
	std::uint32_t processId = 0; // PID приложения (Vladick через него захватывай приложения, но только проверяй всё время существует ли такое приложение. МБ отвалится или закроют)
	std::wstring deviceId; // ID устройства вывода (Владикс, это тебе для наушником и устройств вывода)
};

struct AudioState {
	std::optional<AudioSource> selectedSource;
};

std::vector<AudioSource> GetRunningApplications();
std::vector<AudioSource> GetOutputDevices();
