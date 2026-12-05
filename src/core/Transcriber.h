#pragma once

#include "core/AudioProcessor.h"
#include <string>
#include <vector>

struct TranscriptEntry {
	int speakerId = 1;
	std::string speakerLabel; // Например, "Спикер 1"
	std::string text;         // Распознанный текст фразы
	std::string timestamp;    // Время "ЧЧ:ММ:СС"
};

namespace Transcriber {

// Запускает фоновый поток распознавания речи (whisper.cpp).
void Start();

// Останавливает поток и выгружает модель.
void Stop();

// Добавляет очищенную фразу в очередь на транскрибацию.
void EnqueueSegment(SpeechSegment segment);

std::vector<std::string> InstalledModels();
void SelectModel(const std::string& name);
void SetSpeechTerms(const std::string& terms);

// Индекс языка из GetTranslationOptions().
void SetLanguageMode(int translationIndex);

// Возвращает копию всех распознанных реплик для отрисовки в TranscriptPanel.
std::vector<TranscriptEntry> GetEntries();

// Очищает ленту транскрипта.
void ClearEntries();

// Возвращает статус движка (например, "Модель загружена: ggml-base.bin" или подсказку, если модель не найдена).
std::string GetEngineStatus();

} // namespace Transcriber
