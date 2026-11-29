//Может еще что-то прийдется добавить в интерфейс, если придумаем новые требования к нормализации аудио
#pragma once

#include "core/audio/AudioTypes.h"
#include <optional>

namespace core::audio {

    class IAudioNormalizer {
    public:
        virtual ~IAudioNormalizer() = default;//Автоочистка данных от утечек памяти

        [[nodiscard]] virtual std::optional<NormalizedAudioChunk> process(const RawAudioChunk& input) = 0;
		//Должно возвращать нормализованный аудиочанк, если он готов. Если нет, то возвращает std::nullopt (пустота)
        virtual void reset() = 0;//Должно сбрасывать буферы, если поменялся входной поток
    };

} // namespace core::audio