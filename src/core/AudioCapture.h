#pragma once

#include "core/AudioSources.h"
#include <string>

namespace AudioCapture {

// Запускает (или перезапускает) фоновый захват звука с выбранного приложения или устройства вывода.
// После запуска все очищенные и нарезанные фразы автоматически отправляются в Transcriber.
void Start(const AudioSource& source);

// Останавливает захват звука (безопасно вызывать при выходе из приложения).
void Stop();

// Возвращает true, если сейчас идёт активный захват звука.
bool IsRunning();

// Текущий уровень громкости (0.0 .. 1.0) и текстовый статус для UI.
float GetCurrentLevel();
std::string GetStatusText();

} // namespace AudioCapture
