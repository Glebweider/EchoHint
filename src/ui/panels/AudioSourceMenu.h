#pragma once

#include "core/AudioSources.h"

// Кнопка выбора аудиоисточника (приложения или устройства вывода) и выпадающее меню к ней.
void DrawAudioSourceDropdown(AudioState& audio);

// Компактный индикатор выбранного аудиоисточника для свёрнутого состояния главной панели.
void DrawCompactAudioSource(const AudioState& audio);
