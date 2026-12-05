#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

struct SpeechSegment {
	std::vector<float> samples16k; // Очищенное аудио 16 кГц моно float32 (готово для whisper.cpp)
	int speakerId = 1;             // Номер спикера (1, 2, 3...)
};

// Акустический трекер спикеров: оценивает тембр (F0 + спектральный профиль) каждой фразы
// и определяет, говорит ли тот же человек или другой.
class SpeakerTracker {
public:
	int IdentifySpeaker(const std::vector<float>& samples16k, float silenceBeforeSec);
	void Reset();

private:
	struct SpeakerProfile {
		float f0Hz = 0.0f;
		std::array<float, 6> bandProfile{};
		int count = 0;
	};

	std::vector<SpeakerProfile> speakers_;
	int lastSpeakerId_ = 1;
};

// Конвейер очистки звука (High-Pass + Noise Gate + AGC) и нарезки на фразы (VAD).
// Нарезает фразы по паузе ~650 мс или принудительно не реже 12 секунд,
// чтобы длинный монолог не копился в одном сообщении.
class AudioProcessor {
public:
	static constexpr int kSampleRate = 16000;
	static constexpr size_t kFrameSamples = 320; // 20 мс при 16 кГц

	AudioProcessor();
	void Reset();

	// Подаёт порцию 16 кГц моно-семплов. Готовые очищенные фразы добавляет в outSegments.
	void ProcessSamples(const float* samples, size_t count, std::vector<SpeechSegment>& outSegments);

	// Принудительно завершает текущую фразу (например, при остановке или смене источника).
	void Flush(std::vector<SpeechSegment>& outSegments);

	// Текущий уровень сигнала (0..1) для индикации в UI.
	float CurrentLevel() const { return currentLevel_; }

private:
	void ProcessFrame(const float* frame, std::vector<SpeechSegment>& outSegments);
	void FinalizeSegment(std::vector<SpeechSegment>& outSegments);

	// Состояние High-Pass фильтра (~85 Гц)
	float hpPrevIn_ = 0.0f;
	float hpPrevOut_ = 0.0f;

	// Адаптивная оценка шума и усиление (AGC)
	float noiseFloorRms_ = 0.004f;
	float agcGain_ = 1.0f;
	float currentLevel_ = 0.0f;

	// Состояние VAD
	bool inSpeech_ = false;
	size_t speechFrames_ = 0;
	size_t silenceFrames_ = 0;
	size_t totalSilenceFramesSinceLastSpeech_ = 0;

	std::vector<float> preRollBuffer_;   // Кольцевой буфер 250 мс до начала речи
	std::vector<float> activeSegment_;   // Накапливаемая текущая фраза
	SpeakerTracker speakerTracker_;
};
