#include "core/AudioProcessor.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr size_t kPreRollFrames = 12;          // 240 мс пре-буфера до начала речи
constexpr size_t kMinSpeechFrames = 18;        // 360 мс минимум, чтобы отсеять щелчки
constexpr size_t kEndPauseFrames = 32;         // 640 мс тишины -> конец фразы
constexpr size_t kSoftMaxFrames = 500;         // 10 сек -> режем на ближайшей микро-паузе (120 мс)
constexpr size_t kHardMaxFrames = 600;         // 12 сек -> жёсткая нарезка в любом случае

// Вычисляет базовую частоту голоса F0 (в Гц) методом автокорреляции для 16 кГц.
float EstimatePitchHz(const float* samples, size_t count) {
	if (count < 640) {
		return 0.0f;
	}
	// Берём центральное окно до 3200 семплов (200 мс) с максимальной энергией.
	const size_t window = std::min<size_t>(count, 3200);
	const size_t offset = (count - window) / 2;
	const float* x = samples + offset;

	float energy = 0.0f;
	for (size_t i = 0; i < window; ++i) {
		energy += x[i] * x[i];
	}
	if (energy < 1e-4f) {
		return 0.0f;
	}

	// Диапазон человеческого голоса: 75 Гц (lag 213) .. 320 Гц (lag 50)
	constexpr size_t kMinLag = 50;
	constexpr size_t kMaxLag = 213;
	float bestCorr = 0.0f;
	size_t bestLag = 0;

	for (size_t lag = kMinLag; lag <= kMaxLag && lag < window; ++lag) {
		float num = 0.0f;
		float denA = 0.0f;
		float denB = 0.0f;
		const size_t n = window - lag;
		for (size_t i = 0; i < n; ++i) {
			num += x[i] * x[i + lag];
			denA += x[i] * x[i];
			denB += x[i + lag] * x[i + lag];
		}
		const float denom = std::sqrt(denA * denB) + 1e-9f;
		const float corr = num / denom;
		if (corr > bestCorr) {
			bestCorr = corr;
			bestLag = lag;
		}
	}

	if (bestCorr < 0.45f || bestLag == 0) {
		return 0.0f;
	}
	return static_cast<float>(AudioProcessor::kSampleRate) / static_cast<float>(bestLag);
}

// Считает 6-полосный спектральный профиль (Goertzel-энергии) для оценки тембра голоса.
std::array<float, 6> ComputeBandProfile(const float* samples, size_t count) {
	constexpr std::array<float, 6> kCenters = {180.0f, 350.0f, 700.0f, 1400.0f, 2600.0f, 4500.0f};
	std::array<float, 6> bands{};
	if (count < 256) {
		return bands;
	}

	const size_t n = std::min<size_t>(count, 4096);
	const float* x = samples + (count - n) / 2;

	float normSum = 1e-9f;
	for (size_t b = 0; b < kCenters.size(); ++b) {
		const float omega = 2.0f * kPi * kCenters[b] / static_cast<float>(AudioProcessor::kSampleRate);
		const float coeff = 2.0f * std::cos(omega);
		float s1 = 0.0f;
		float s2 = 0.0f;
		for (size_t i = 0; i < n; ++i) {
			const float s0 = x[i] + coeff * s1 - s2;
			s2 = s1;
			s1 = s0;
		}
		const float power = std::max(0.0f, s1 * s1 + s2 * s2 - coeff * s1 * s2);
		bands[b] = std::log1p(std::sqrt(power) / static_cast<float>(n));
		normSum += bands[b] * bands[b];
	}

	const float invNorm = 1.0f / std::sqrt(normSum);
	for (float& v : bands) {
		v *= invNorm;
	}
	return bands;
}

float CosineSimilarity(const std::array<float, 6>& a, const std::array<float, 6>& b) {
	float dot = 0.0f;
	for (size_t i = 0; i < a.size(); ++i) {
		dot += a[i] * b[i];
	}
	return dot;
}

} // namespace

void SpeakerTracker::Reset() {
	speakers_.clear();
	lastSpeakerId_ = 1;
}

int SpeakerTracker::IdentifySpeaker(const std::vector<float>& samples16k, float silenceBeforeSec) {
	const float f0 = EstimatePitchHz(samples16k.data(), samples16k.size());
	const auto bands = ComputeBandProfile(samples16k.data(), samples16k.size());

	if (speakers_.empty()) {
		speakers_.push_back({f0, bands, 1});
		lastSpeakerId_ = 1;
		return 1;
	}

	// Если пауза перед фразой очень короткая (принудительная нарезка монолога), скорее всего это тот же спикер.
	if (silenceBeforeSec < 0.25f) {
		return lastSpeakerId_;
	}

	int bestIdx = -1;
	float bestScore = -1.0f;

	for (size_t i = 0; i < speakers_.size(); ++i) {
		const auto& sp = speakers_[i];
		float score = CosineSimilarity(bands, sp.bandProfile);
		if (f0 > 0.0f && sp.f0Hz > 0.0f) {
			const float pitchRatio = std::abs(f0 - sp.f0Hz) / std::max(f0, sp.f0Hz);
			score -= pitchRatio * 0.45f;
		}
		if (score > bestScore) {
			bestScore = score;
			bestIdx = static_cast<int>(i);
		}
	}

	// Порог: если профиль заметно отличается и спикеров меньше 5, регистрируем нового спикера.
	if (bestScore < 0.84f && speakers_.size() < 5) {
		speakers_.push_back({f0, bands, 1});
		lastSpeakerId_ = static_cast<int>(speakers_.size());
		return lastSpeakerId_;
	}

	if (bestIdx >= 0) {
		auto& sp = speakers_[bestIdx];
		const float alpha = 1.0f / static_cast<float>(std::min(sp.count + 1, 10));
		if (f0 > 0.0f) {
			sp.f0Hz = (sp.f0Hz > 0.0f) ? (sp.f0Hz * (1.0f - alpha) + f0 * alpha) : f0;
		}
		for (size_t b = 0; b < sp.bandProfile.size(); ++b) {
			sp.bandProfile[b] = sp.bandProfile[b] * (1.0f - alpha) + bands[b] * alpha;
		}
		++sp.count;
		lastSpeakerId_ = bestIdx + 1;
	}
	return lastSpeakerId_;
}

AudioProcessor::AudioProcessor() {
	Reset();
}

void AudioProcessor::Reset() {
	hpPrevIn_ = 0.0f;
	hpPrevOut_ = 0.0f;
	noiseFloorRms_ = 0.004f;
	agcGain_ = 1.0f;
	currentLevel_ = 0.0f;
	inSpeech_ = false;
	speechFrames_ = 0;
	silenceFrames_ = 0;
	totalSilenceFramesSinceLastSpeech_ = 0;
	preRollBuffer_.clear();
	activeSegment_.clear();
	speakerTracker_.Reset();
}

void AudioProcessor::ProcessSamples(const float* samples, size_t count, std::vector<SpeechSegment>& outSegments) {
	if (!samples || count == 0) {
		return;
	}

	// Временный буфер на один кадр (20 мс).
	static thread_local std::vector<float> residual;
	residual.insert(residual.end(), samples, samples + count);

	size_t offset = 0;
	while (offset + kFrameSamples <= residual.size()) {
		ProcessFrame(residual.data() + offset, outSegments);
		offset += kFrameSamples;
	}

	if (offset > 0) {
		residual.erase(residual.begin(), residual.begin() + static_cast<std::ptrdiff_t>(offset));
	}
}

void AudioProcessor::Flush(std::vector<SpeechSegment>& outSegments) {
	if (inSpeech_ && speechFrames_ >= kMinSpeechFrames) {
		FinalizeSegment(outSegments);
	}
	inSpeech_ = false;
	speechFrames_ = 0;
	silenceFrames_ = 0;
	activeSegment_.clear();
}

void AudioProcessor::ProcessFrame(const float* rawFrame, std::vector<SpeechSegment>& outSegments) {
	std::array<float, kFrameSamples> cleaned{};

	// 1. High-pass фильтр (~85 Гц при 16 кГц): y[n] = a * (y[n-1] + x[n] - x[n-1])
	constexpr float kHpAlpha = 0.967f;
	float sumSq = 0.0f;
	size_t zeroCrossings = 0;

	for (size_t i = 0; i < kFrameSamples; ++i) {
		const float x = rawFrame[i];
		const float y = kHpAlpha * (hpPrevOut_ + x - hpPrevIn_);
		hpPrevIn_ = x;
		hpPrevOut_ = y;
		cleaned[i] = y;
		sumSq += y * y;
		if (i > 0 && ((cleaned[i - 1] >= 0.0f) != (y >= 0.0f))) {
			++zeroCrossings;
		}
	}

	const float rms = std::sqrt(sumSq / static_cast<float>(kFrameSamples));
	const float zcr = static_cast<float>(zeroCrossings) / static_cast<float>(kFrameSamples);

	// 2. Адаптивный порог речи относительно уровня фонового шума.
	const float speechThreshold = std::max(0.010f, noiseFloorRms_ * 2.6f);
	const bool isVoiceFrame = (rms > speechThreshold) && (zcr < 0.45f);

	if (!isVoiceFrame) {
		// Медленно подстраиваем уровень шума в паузах.
		noiseFloorRms_ = noiseFloorRms_ * 0.985f + std::min(rms, 0.03f) * 0.015f;
	}

	// VAD определяет границы фразы. Сохраняем тихие согласные между голосовыми кадрами.
	if (isVoiceFrame && rms > 0.005f) {
		const float desiredGain = std::clamp(0.14f / rms, 0.6f, 4.5f);
		agcGain_ = agcGain_ * 0.92f + desiredGain * 0.08f;
	}
	const float totalGain = agcGain_;
	for (float& s : cleaned) {
		s = std::clamp(s * totalGain, -0.95f, 0.95f);
	}

	currentLevel_ = currentLevel_ * 0.8f + std::clamp(rms * 6.0f, 0.0f, 1.0f) * 0.2f;

	// 4. Логика VAD (начало, пауза, принудительная нарезка длинных фраз).
	if (!inSpeech_) {
		if (isVoiceFrame) {
			inSpeech_ = true;
			speechFrames_ = 1;
			silenceFrames_ = 0;
			activeSegment_.insert(activeSegment_.end(), preRollBuffer_.begin(), preRollBuffer_.end());
			activeSegment_.insert(activeSegment_.end(), cleaned.begin(), cleaned.end());
			preRollBuffer_.clear();
		} else {
			++totalSilenceFramesSinceLastSpeech_;
			preRollBuffer_.insert(preRollBuffer_.end(), cleaned.begin(), cleaned.end());
			constexpr size_t kMaxPreRollSamples = kPreRollFrames * kFrameSamples;
			if (preRollBuffer_.size() > kMaxPreRollSamples) {
				const size_t drop = preRollBuffer_.size() - kMaxPreRollSamples;
				preRollBuffer_.erase(preRollBuffer_.begin(), preRollBuffer_.begin() + static_cast<std::ptrdiff_t>(drop));
			}
		}
		return;
	}

	activeSegment_.insert(activeSegment_.end(), cleaned.begin(), cleaned.end());
	++speechFrames_;

	if (isVoiceFrame) {
		silenceFrames_ = 0;
	} else {
		++silenceFrames_;
	}

	const bool endedByPause = (silenceFrames_ >= kEndPauseFrames);
	const bool endedBySoftLimit = (speechFrames_ >= kSoftMaxFrames && silenceFrames_ >= 6); // 120 мс микро-пауза после 10 сек
	const bool endedByHardLimit = (speechFrames_ >= kHardMaxFrames);

	if (endedByPause || endedBySoftLimit || endedByHardLimit) {
		if (speechFrames_ >= kMinSpeechFrames) {
			FinalizeSegment(outSegments);
		}
		inSpeech_ = false;
		speechFrames_ = 0;
		silenceFrames_ = 0;
		totalSilenceFramesSinceLastSpeech_ = endedByPause ? kEndPauseFrames : 0;
		activeSegment_.clear();
	}
}

void AudioProcessor::FinalizeSegment(std::vector<SpeechSegment>& outSegments) {
	const float silenceSec = static_cast<float>(totalSilenceFramesSinceLastSpeech_ * kFrameSamples) /
	                         static_cast<float>(kSampleRate);
	const int speaker = speakerTracker_.IdentifySpeaker(activeSegment_, silenceSec);
	outSegments.push_back({std::move(activeSegment_), speaker});
}
