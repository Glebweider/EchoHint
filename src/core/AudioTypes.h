//Я буду срать коментами, потому что сам слабо вдупляю что происходит btw
#pragma once
#include <cstdint>
#include <vector>
#include <chrono>

//Неймспейс для аудио-форматов, core, чтобы отделить от оверлея.
namespace core::audio {
	//Требования whisper`а к формату аудио на входе
	constexpr uint32_t kTargetSampleRate = 16000;
	constexpr uint16_t kTargetChannels = 1;
	//Таймер для меток времени. Юзаю steady_clock, чтобы не словить баги с изменением системного времени
	using Timestamp = std::chrono::steady_clock::time_point;
	//Формат сэмпла во входном аудиопотоке. 
	enum class SampleType {
		Unknown = 0,
		Int16,
		Int32,
		Float32
	};
	//Конвертированый входной аудиопоток
	struct AudioFormat {
		uint32_t sampleRate = 0;	// Частота записи в герцах
		uint8_t channels = 0; 
		//Количество каналов, в теории, должно хватить, сомневаюсь, что нас будут юзать с звуковой картой на 260+ каналов
		SampleType sampleType = SampleType::Unknown;

		bool operator==(const AudioFormat& other) const = default;
		//Задает автоматически сравнение всех полей структуры
	};
	//Структура для хранения аудиочанка на входе
	struct RawAudioChunk {
		AudioFormat format;//Формат аудиочанка
		std::vector<uint8_t> data;//Сырые данные аудиочанка, можно будет поменять длительность поменяв размер вектора
		Timestamp timestamp;
	};
	//Структура для аудиочанка на выход
	struct NormalizedAudioChunk {
		std::vector<float> samples;
		Timestamp timestamp;
	};
}//namespace core::audio