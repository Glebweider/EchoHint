#include "core/AudioCapture.h"
#include "core/AudioProcessor.h"
#include "core/Log.h"
#include "core/Transcriber.h"
#include "platform/WinUtils.h"

#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>

#pragma comment(lib, "mmdevapi.lib")

namespace AudioCapture {

namespace {

using Microsoft::WRL::ComPtr;

std::mutex gCaptureMutex;
std::jthread gCaptureThread;
std::atomic<bool> gRunning{false};
std::atomic<float> gLevel{0.0f};
std::mutex gStatusMutex;
std::string gStatusText = "Источник не выбран";

void SetStatus(const std::string& status) {
	std::lock_guard lock(gStatusMutex);
	gStatusText = status;
}

// Обработчик асинхронной активации WASAPI Process Loopback (Windows 10 2004+ / Windows 11).
class LoopbackActivationHandler final
	: public Microsoft::WRL::RuntimeClass<
		  Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
		  Microsoft::WRL::FtmBase,
		  IActivateAudioInterfaceCompletionHandler> {
public:
	explicit LoopbackActivationHandler(HANDLE readyEvent) : readyEvent_(readyEvent) {}

	STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation* operation) override {
		if (operation) {
			ComPtr<IUnknown> unk;
			HRESULT hrOp = E_FAIL;
			if (SUCCEEDED(operation->GetActivateResult(&hrOp, unk.GetAddressOf())) && SUCCEEDED(hrOp) && unk) {
				unk.As(&audioClient_);
			}
			activateHr_ = hrOp;
		}
		SetEvent(readyEvent_);
		return S_OK;
	}

	HRESULT ResultHr() const { return activateHr_; }
	ComPtr<IAudioClient> TakeClient() { return std::move(audioClient_); }

private:
	HANDLE readyEvent_ = nullptr;
	HRESULT activateHr_ = E_FAIL;
	ComPtr<IAudioClient> audioClient_;
};

// Конвертирует пакет WASAPI (float32 или PCM 16-bit, любое число каналов и частоту) в 16 кГц моно float32.
void ConvertAndResampleTo16kMono(const BYTE* data, UINT32 frameCount, const WAVEFORMATEX* fmt,
                                 std::vector<float>& out16k) {
	out16k.clear();
	if (!data || frameCount == 0 || !fmt || fmt->nChannels == 0 || fmt->nSamplesPerSec == 0) {
		return;
	}

	const int channels = fmt->nChannels;
	bool isFloat = (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
	if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
		const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
		isFloat = (ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
	}

	std::vector<float> mono(frameCount, 0.0f);
	if (isFloat && fmt->wBitsPerSample == 32) {
		const float* f = reinterpret_cast<const float*>(data);
		for (UINT32 i = 0; i < frameCount; ++i) {
			float sum = 0.0f;
			for (int c = 0; c < channels; ++c) {
				sum += f[i * channels + c];
			}
			mono[i] = sum / static_cast<float>(channels);
		}
	} else if (fmt->wBitsPerSample == 16) {
		const int16_t* pcm = reinterpret_cast<const int16_t*>(data);
		for (UINT32 i = 0; i < frameCount; ++i) {
			float sum = 0.0f;
			for (int c = 0; c < channels; ++c) {
				sum += static_cast<float>(pcm[i * channels + c]) / 32768.0f;
			}
			mono[i] = sum / static_cast<float>(channels);
		}
	} else if (!isFloat && fmt->wBitsPerSample == 24) {
		for (UINT32 i = 0; i < frameCount; ++i) {
			float sum = 0.0f;
			for (int c = 0; c < channels; ++c) {
				const BYTE* p = data + (i * channels + c) * 3;
				int32_t v = (static_cast<int32_t>(static_cast<int8_t>(p[2])) << 16) |
				            (static_cast<int32_t>(p[1]) << 8) | static_cast<int32_t>(p[0]);
				sum += static_cast<float>(v) / 8388608.0f;
			}
			mono[i] = sum / static_cast<float>(channels);
		}
	} else if (!isFloat && fmt->wBitsPerSample == 32) {
		const int32_t* pcm = reinterpret_cast<const int32_t*>(data);
		for (UINT32 i = 0; i < frameCount; ++i) {
			float sum = 0.0f;
			for (int c = 0; c < channels; ++c) {
				sum += static_cast<float>(static_cast<double>(pcm[i * channels + c]) / 2147483648.0);
			}
			mono[i] = sum / static_cast<float>(channels);
		}
	} else {
		return;
	}

	if (fmt->nSamplesPerSec == AudioProcessor::kSampleRate) {
		out16k = std::move(mono);
		return;
	}

	// Линейный ресемплинг в 16 кГц
	const double step = static_cast<double>(fmt->nSamplesPerSec) / static_cast<double>(AudioProcessor::kSampleRate);
	const size_t outCount = static_cast<size_t>(std::floor(static_cast<double>(frameCount) / step));
	if (outCount == 0) {
		return;
	}

	out16k.resize(outCount);
	for (size_t i = 0; i < outCount; ++i) {
		const double srcPos = static_cast<double>(i) * step;
		const size_t idx0 = static_cast<size_t>(srcPos);
		const size_t idx1 = std::min(idx0 + 1, static_cast<size_t>(frameCount - 1));
		const float frac = static_cast<float>(srcPos - static_cast<double>(idx0));
		out16k[i] = mono[idx0] * (1.0f - frac) + mono[idx1] * frac;
	}
}

bool InitProcessLoopbackClient(uint32_t processId, ComPtr<IAudioClient>& outClient, WAVEFORMATEX& outFormat) {
	AUDIOCLIENT_ACTIVATION_PARAMS params{};
	params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
	params.ProcessLoopbackParams.TargetProcessId = processId;
	params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;

	PROPVARIANT activateParams{};
	activateParams.vt = VT_BLOB;
	activateParams.blob.cbSize = sizeof(params);
	activateParams.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

	HANDLE readyEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (!readyEvent) {
		return false;
	}

	auto handler = Microsoft::WRL::Make<LoopbackActivationHandler>(readyEvent);
	ComPtr<IActivateAudioInterfaceAsyncOperation> asyncOp;

	HRESULT hr = ActivateAudioInterfaceAsync(
		VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
		__uuidof(IAudioClient),
		&activateParams,
		handler.Get(),
		asyncOp.GetAddressOf()
	);
	if (FAILED(hr)) {
		CloseHandle(readyEvent);
		LogError("Audio", "ActivateAudioInterfaceAsync не удался (возможно, нужна Windows 10 2004+)");
		return false;
	}

	WaitForSingleObject(readyEvent, 5000);
	CloseHandle(readyEvent);

	if (FAILED(handler->ResultHr())) {
		LogError("Audio", "Ошибка активации Process Loopback для PID " + std::to_string(processId));
		return false;
	}

	outClient = handler->TakeClient();
	if (!outClient) {
		return false;
	}

	// Для Process Loopback задаём формат явно (48 кГц стерео float32 — стандартный формат микшера Windows).
	std::memset(&outFormat, 0, sizeof(outFormat));
	outFormat.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
	outFormat.nChannels = 2;
	outFormat.nSamplesPerSec = 48000;
	outFormat.wBitsPerSample = 32;
	outFormat.nBlockAlign = outFormat.nChannels * (outFormat.wBitsPerSample / 8);
	outFormat.nAvgBytesPerSec = outFormat.nSamplesPerSec * outFormat.nBlockAlign;

	constexpr REFERENCE_TIME kBufferDuration = 1000000; // 100 мс
	hr = outClient->Initialize(
		AUDCLNT_SHAREMODE_SHARED,
		AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
		kBufferDuration, 0, &outFormat, nullptr
	);
	return SUCCEEDED(hr);
}

bool InitDeviceLoopbackClient(const std::wstring& deviceId, ComPtr<IAudioClient>& outClient, WAVEFORMATEX& outFormat) {
	ComPtr<IMMDeviceEnumerator> enumerator;
	if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
	                            IID_PPV_ARGS(enumerator.GetAddressOf())))) {
		return false;
	}

	ComPtr<IMMDevice> device;
	if (FAILED(enumerator->GetDevice(deviceId.c_str(), device.GetAddressOf()))) {
		LogError("Audio", "Не удалось открыть выбранное устройство вывода");
		return false;
	}

	if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
	                            reinterpret_cast<void**>(outClient.GetAddressOf())))) {
		return false;
	}

	WAVEFORMATEX* mixFormat = nullptr;
	if (FAILED(outClient->GetMixFormat(&mixFormat)) || !mixFormat) {
		return false;
	}

	// Копируем базовый формат; если это EXTENSIBLE, проверяем SubFormat.
	std::memcpy(&outFormat, mixFormat, sizeof(WAVEFORMATEX));
	if (mixFormat->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mixFormat->cbSize >= 22) {
		const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mixFormat);
		if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) {
			outFormat.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
		} else if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_PCM) {
			outFormat.wFormatTag = WAVE_FORMAT_PCM;
		}
		outFormat.cbSize = 0;
	}

	constexpr REFERENCE_TIME kBufferDuration = 1000000; // 100 мс
	const HRESULT hr = outClient->Initialize(
		AUDCLNT_SHAREMODE_SHARED,
		AUDCLNT_STREAMFLAGS_LOOPBACK,
		kBufferDuration, 0, mixFormat, nullptr
	);
	CoTaskMemFree(mixFormat);
	if (FAILED(hr)) {
		LogError("Audio", "IAudioClient::Initialize(LOOPBACK) ошибка HRESULT=" + std::to_string(static_cast<unsigned long>(hr)));
	}
	return SUCCEEDED(hr);
}

void CaptureWorker(AudioSource source, std::stop_token stop) {
	const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	struct ComGuard {
		HRESULT hr;
		~ComGuard() {
			if (SUCCEEDED(hr)) {
				CoUninitialize();
			}
		}
	} com{comHr};

	ComPtr<IAudioClient> audioClient;
	WAVEFORMATEX format{};
	const bool ok = (source.type == AudioSourceType::Application)
		? InitProcessLoopbackClient(source.processId, audioClient, format)
		: InitDeviceLoopbackClient(source.deviceId, audioClient, format);

	if (!ok || !audioClient) {
		SetStatus("Ошибка запуска захвата: " + source.name);
		gRunning = false;
		gLevel = 0.0f;
		return;
	}

	ComPtr<IAudioCaptureClient> captureClient;
	if (FAILED(audioClient->GetService(IID_PPV_ARGS(captureClient.GetAddressOf())))) {
		SetStatus("Не удалось получить поток захвата");
		gRunning = false;
		return;
	}

	HANDLE sampleEvent = nullptr;
	if (source.type == AudioSourceType::Application) {
		sampleEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (!sampleEvent || FAILED(audioClient->SetEventHandle(sampleEvent))) {
			if (sampleEvent) CloseHandle(sampleEvent);
			SetStatus("Ошибка настройки события аудиопотока");
			gRunning = false;
			return;
		}
	}

	if (FAILED(audioClient->Start())) {
		if (sampleEvent) CloseHandle(sampleEvent);
		SetStatus("Ошибка старта аудиопотока");
		LogError("Audio", "IAudioClient::Start() завершился ошибкой");
		gRunning = false;
		return;
	}

	LogInfo("Audio", "Захват звука запущен: " + source.name + " (" + std::to_string(format.nSamplesPerSec) + " Гц, " + std::to_string(format.nChannels) + " кан., " + std::to_string(format.wBitsPerSample) + " бит)");
	SetStatus("Слушаю: " + source.name);

	AudioProcessor processor;
	std::vector<float> resampled16k;
	std::vector<SpeechSegment> readySegments;
	bool loggedFirstAudio = false;
	bool loggedFirstSegment = false;

	while (!stop.stop_requested()) {
		if (sampleEvent) {
			WaitForSingleObject(sampleEvent, 100);
		} else {
			Sleep(15);
		}

		UINT32 packetFrames = 0;
		while (SUCCEEDED(captureClient->GetNextPacketSize(&packetFrames)) && packetFrames > 0) {
			BYTE* data = nullptr;
			UINT32 framesRead = 0;
			DWORD flags = 0;

			if (FAILED(captureClient->GetBuffer(&data, &framesRead, &flags, nullptr, nullptr))) {
				break;
			}

			if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
				resampled16k.assign(framesRead / std::max<UINT32>(1, format.nSamplesPerSec / 16000), 0.0f);
			} else {
				ConvertAndResampleTo16kMono(data, framesRead, &format, resampled16k);
			}

			captureClient->ReleaseBuffer(framesRead);

			if (!resampled16k.empty()) {
				if (!loggedFirstAudio && !(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
					loggedFirstAudio = true;
					LogInfo("Audio", "Получен первый непустой аудиопоток от: " + source.name);
				}
				readySegments.clear();
				processor.ProcessSamples(resampled16k.data(), resampled16k.size(), readySegments);
				gLevel = processor.CurrentLevel();

				for (SpeechSegment& seg : readySegments) {
					if (!loggedFirstSegment) {
						loggedFirstSegment = true;
						LogInfo("Audio", "Выделена первая фраза (" + std::to_string(seg.samples16k.size() / 16) + " мс), отправка в Whisper");
					}
					Transcriber::EnqueueSegment(std::move(seg));
				}
			}
		}
	}

	// Завершаем недосказанную фразу при остановке.
	readySegments.clear();
	processor.Flush(readySegments);
	for (SpeechSegment& seg : readySegments) {
		Transcriber::EnqueueSegment(std::move(seg));
	}

	audioClient->Stop();
	if (sampleEvent) CloseHandle(sampleEvent);
	gLevel = 0.0f;
	gRunning = false;
	LogInfo("Audio", "Захват звука остановлен: " + source.name);
}

} // namespace

void Start(const AudioSource& source) {
	Stop();
	std::lock_guard lock(gCaptureMutex);
	gRunning = true;
	SetStatus("Подключение: " + source.name);
	gCaptureThread = std::jthread([source](std::stop_token stop) {
		CaptureWorker(source, stop);
	});
}

void Stop() {
	std::lock_guard lock(gCaptureMutex);
	if (gCaptureThread.joinable()) {
		gCaptureThread.request_stop();
		gCaptureThread.join();
	}
	gRunning = false;
	gLevel = 0.0f;
	SetStatus("Источник не выбран");
}

bool IsRunning() {
	return gRunning.load();
}

float GetCurrentLevel() {
	return gLevel.load();
}

std::string GetStatusText() {
	std::lock_guard lock(gStatusMutex);
	return gStatusText;
}

} // namespace AudioCapture
