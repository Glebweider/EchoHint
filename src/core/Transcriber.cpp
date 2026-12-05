#include "core/Transcriber.h"
#include "core/Log.h"
#include "core/AppOptions.h"
#include "platform/WinHttpClient.h"

#ifdef ECHOHINT_HAS_WHISPER
#include "whisper.h"
#endif

#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <map>
#include <memory>
#include <optional>

namespace Transcriber {

namespace {

using namespace std;

mutex gQueueMutex;
condition_variable_any gQueueCv;
deque<SpeechSegment> gQueue;
jthread gWorkerThread;
jthread gHelperThread;
string gSelectedModel;
int gBusy = 0;
int gNextJob = 1;
int gNextPublish = 1;
map<int, optional<TranscriptEntry>> gCompleted;

mutex gEntriesMutex;
vector<TranscriptEntry> gEntries;
constexpr size_t kMaxEntriesInUi = 200;

atomic<int> gLanguageMode{2};
mutex gTermsMutex;
string gSpeechTerms;
mutex gStatusMutex;
string gEngineStatus = "Ожидание речи";

void SetEngineStatus(const string& status) {
	lock_guard lock(gStatusMutex);
	gEngineStatus = status;
}

string CurrentTimeStamp() {
	const time_t now = time(nullptr);
	tm local{};
	localtime_s(&local, &now);
	char buf[16]{};
	snprintf(buf, sizeof(buf), "%02d:%02d:%02d", local.tm_hour, local.tm_min, local.tm_sec);
	return buf;
}

string TrimWhitespace(string s) {
	const auto notSpace = [](unsigned char ch) { return ch > ' '; };
	s.erase(s.begin(), find_if(s.begin(), s.end(), notSpace));
	s.erase(find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
	return s;
}

bool IsNoisePlaceholder(const string& text) {
	if (text.empty())
		return true;
	return text == "[BLANK_AUDIO]" || text == "[музыка]" || text == "(музыка)" ||
	       text == "[Music]" || text == "[Silence]" || text == "Продолжение следует...";
}

map<string, filesystem::path> FindModels() {
	vector<filesystem::path> searchDirs;

#ifdef ECHOHINT_SOURCE_DIR
	// 0. Папка models\ в корне проекта (удобно при запуске из IDE)
	searchDirs.push_back(filesystem::path(ECHOHINT_SOURCE_DIR) / L"models");
#endif

	// 1. %LOCALAPPDATA%\EchoHint\models
	PWSTR localAppData = nullptr;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) {
		searchDirs.push_back(filesystem::path(localAppData) / L"EchoHint" / L"models");
		CoTaskMemFree(localAppData);
	}

	// 2. Папка models\ рядом с .exe
	wchar_t exePath[MAX_PATH]{};
	if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
		searchDirs.push_back(filesystem::path(exePath).parent_path() / L"models");
	}

	map<string, filesystem::path> result;
	error_code error;
	for (const auto& dir : searchDirs) {
		for (const auto& entry : filesystem::directory_iterator(dir, error)) {
			const auto name = entry.path().filename().u8string();
			const string id(name.begin(), name.end());
			if (id.starts_with("ggml-") && !id.starts_with("ggml-silero-") && id.ends_with(".bin") && entry.is_regular_file(error))
				result.try_emplace(id, entry.path());
		}
	}
	return result;
}

constexpr const char* kDefaultModelName = "ggml-large-v3-turbo-q5_0.bin";
constexpr const wchar_t* kDefaultModelUrl =
    L"https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin";

filesystem::path GetDefaultModelsDir() {
	PWSTR localAppData = nullptr;
	if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)))
		return {};
	filesystem::path dir = filesystem::path(localAppData) / L"EchoHint" / L"models";
	CoTaskMemFree(localAppData);
	error_code error;
	filesystem::create_directories(dir, error);
	return dir;
}

mutex gDownloadMutex;

bool EnsureDefaultModelExists(stop_token stop) {
	lock_guard dlLock(gDownloadMutex);
	if (!FindModels().empty())
		return true;

	const filesystem::path dir = GetDefaultModelsDir();
	if (dir.empty())
		return false;

	const filesystem::path dest = dir / kDefaultModelName;
	LogInfo("Transcriber", string("Скачивание модели Whisper по умолчанию: ") + kDefaultModelName);
	SetEngineStatus("Скачивание модели: 0%");

	int lastPct = -1;
	uint64_t lastReportedMb = 0;
	const bool ok = Platform::DownloadFileWithProgress(
	    kDefaultModelUrl, dest, stop,
	    [&](uint64_t downloaded, uint64_t total) {
		    const uint64_t dlMb = downloaded / (1024ULL * 1024ULL);
		    if (total > 0) {
			    const int pct = static_cast<int>(min<uint64_t>(100, (downloaded * 100ULL) / total));
			    if (pct != lastPct) {
				    lastPct = pct;
				    const uint64_t totMb = max<uint64_t>(1, total / (1024ULL * 1024ULL));
				    SetEngineStatus("Скачивание модели: " + to_string(pct) + "% (" +
				                    to_string(dlMb) + " / " + to_string(totMb) + " МБ)");
			    }
		    } else if (dlMb >= lastReportedMb + 5) {
			    lastReportedMb = dlMb;
			    SetEngineStatus("Скачивание модели: " + to_string(dlMb) + " МБ");
		    }
	    });

	if (ok) {
		LogInfo("Transcriber", string("Модель Whisper скачана: ") + kDefaultModelName);
		return true;
	}
	if (!stop.stop_requested()) {
		LogWarning("Transcriber", "Не удалось скачать модель Whisper по умолчанию");
		SetEngineStatus("Не удалось скачать модель Whisper");
	}
	return false;
}

filesystem::path GetTempAudioDir() {
	PWSTR localAppData = nullptr;
	if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)))
		return {};
	
	filesystem::path dir = filesystem::path(localAppData) / L"EchoHint" / L"temp_audio";
	CoTaskMemFree(localAppData);
	error_code error;
	filesystem::create_directories(dir, error);
	return dir;
}

// Сохраняет 16 кГц моно float32 в стандартный .wav (PCM 16-bit), чтобы его можно было послушать в плеере.
string SaveSegmentWavToTemp(const SpeechSegment& seg, int seqNum) {
	const filesystem::path dir = GetTempAudioDir();
	if (dir.empty() || seg.samples16k.empty())
		return {};

	char nameBuf[64]{};
	snprintf(nameBuf, sizeof(nameBuf), "seg_%04d_spk%d.wav", seqNum, seg.speakerId);
	const filesystem::path outPath = dir / nameBuf;

	const uint32_t numSamples = static_cast<uint32_t>(seg.samples16k.size());
	const uint32_t dataBytes = numSamples * sizeof(int16_t);
	const uint32_t riffSize = 36 + dataBytes;
	const uint16_t audioFormat = 1; // PCM
	const uint16_t channels = 1;
	const uint32_t sampleRate = AudioProcessor::kSampleRate;
	const uint32_t byteRate = sampleRate * channels * sizeof(int16_t);
	const uint16_t blockAlign = channels * sizeof(int16_t);
	const uint16_t bitsPerSample = 16;

	ofstream out(outPath, ios::binary | ios::trunc);
	if (!out)
		return {};

	out.write("RIFF", 4);
	out.write(reinterpret_cast<const char*>(&riffSize), 4);
	out.write("WAVE", 4);
	out.write("fmt ", 4);
	const uint32_t fmtSize = 16;
	out.write(reinterpret_cast<const char*>(&fmtSize), 4);
	out.write(reinterpret_cast<const char*>(&audioFormat), 2);
	out.write(reinterpret_cast<const char*>(&channels), 2);
	out.write(reinterpret_cast<const char*>(&sampleRate), 4);
	out.write(reinterpret_cast<const char*>(&byteRate), 4);
	out.write(reinterpret_cast<const char*>(&blockAlign), 2);
	out.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
	out.write("data", 4);
	out.write(reinterpret_cast<const char*>(&dataBytes), 4);

	for (float s : seg.samples16k) {
		const float clamped = clamp(s, -1.0f, 1.0f);
		const int16_t pcm = static_cast<int16_t>(clamped * 32767.0f);
		out.write(reinterpret_cast<const char*>(&pcm), 2);
	}
	return nameBuf;
}

#ifdef ECHOHINT_HAS_WHISPER
optional<TranscriptEntry> Recognize(whisper_context* ctx, const SpeechSegment& segment, int seq,
                                    const string& timestamp, stop_token stop) {
	whisper_full_params wparams = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
	wparams.print_progress = false;
	wparams.print_special = false;
	wparams.print_realtime = false;
	wparams.print_timestamps = false;
	wparams.no_context = true;
	wparams.single_segment = true;
	wparams.abort_callback = [](void* data) { return static_cast<stop_token*>(data)->stop_requested(); };
	wparams.abort_callback_user_data = &stop;
	wparams.greedy.best_of = 1;
	wparams.n_threads = max(1, min(8, static_cast<int>(thread::hardware_concurrency())));

	// Each encoder position covers 20 ms. Leave two seconds of silence after the phrase.
	if (whisper_model_n_audio_layer(ctx) >= 32) {
		const size_t samplesPerStep = AudioProcessor::kSampleRate / 50;
		const size_t steps = (segment.samples16k.size() + samplesPerStep - 1) / samplesPerStep;
		const size_t paddedSteps = ((steps + 100 + 63) / 64) * 64;
		wparams.audio_ctx = static_cast<int>(min<size_t>(whisper_model_n_audio_ctx(ctx), paddedSteps));
	}

	// Whisper не понимает "en-ru"/"ru-en" — для смеси русский + українська + English ставим "auto".
	const string_view optId = GetTranslationOption(gLanguageMode.load()).id;
	wparams.language = (optId == "en" || optId == "ru" || optId == "uk") ? optId.data() : "auto";
	wparams.translate = false;

	string terms;
	{
		lock_guard lock(gTermsMutex);
		terms = gSpeechTerms;
	}
	if (terms.empty()) {
		terms = "Разговор на русском, українською мовою и English. Термины: C++, TypeScript, Python, Unreal Engine, CMake, API, DirectX, React, ImGui, Git.";
	}
	wparams.initial_prompt = terms.c_str();

	const string wavName = SaveSegmentWavToTemp(segment, seq);
	const size_t durMs = segment.samples16k.size() * 1000 / AudioProcessor::kSampleRate;
	LogInfo("Transcriber", "Сегмент #" + to_string(seq) + " (" + to_string(durMs) + " мс) сохранён в temp_audio/" + wavName);

	SetEngineStatus("Распознавание фразы…");
	const auto t0 = chrono::steady_clock::now();
	if (whisper_full(ctx, wparams, segment.samples16k.data(), static_cast<int>(segment.samples16k.size())) != 0) {
		if (stop.stop_requested())
			return {};
		SetEngineStatus("Ошибка распознавания фразы");
		LogWarning("Transcriber", "whisper_full завершился с ошибкой");
		return {};
	}
	const auto inferMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - t0).count();

	string fullText;
	const int nSegments = whisper_full_n_segments(ctx);
	for (int i = 0; i < nSegments; ++i) {
		if (whisper_full_get_segment_no_speech_prob(ctx, i) > 0.85f)
			continue;
		if (const char* segText = whisper_full_get_segment_text(ctx, i)) {
			fullText += segText;
		}
	}

	constexpr string_view kReplacement = "\uFFFD";
	size_t pos = 0;
	while ((pos = fullText.find(kReplacement, pos)) != string::npos) {
		fullText.erase(pos, kReplacement.size());
	}
	fullText = TrimWhitespace(move(fullText));
	LogInfo("Transcriber", "Whisper #" + to_string(seq) + " за " + to_string(inferMs) +
	                       " мс (сегментов=" + to_string(nSegments) + "): \"" + fullText + "\"");
	
	if (IsNoisePlaceholder(fullText) || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, fullText.data(), static_cast<int>(fullText.size()), nullptr, 0)) {
		SetEngineStatus("Речь не распознана. Ожидание следующей фразы.");
		return {};
	}

	TranscriptEntry entry;
	entry.speakerId = segment.speakerId;
	entry.speakerLabel = "Спикер " + to_string(segment.speakerId);
	entry.text = move(fullText);
	entry.timestamp = timestamp;
	return entry;
}
#endif

void WorkerLoop(stop_token stop, bool helper) {
#ifndef ECHOHINT_HAS_WHISPER
	SetEngineStatus("Whisper не подключён в этой сборке");
#else
	unique_ptr<whisper_context, decltype(&whisper_free)> ctx(nullptr, whisper_free);
	string loadedModel;
	if (!helper && FindModels().empty()) {
		if (EnsureDefaultModelExists(stop) && !stop.stop_requested()) {
			SetEngineStatus("Ожидание речи");
		}
	}
	while (!stop.stop_requested()) {
		SpeechSegment segment;
		string selected;
		int seq;
		{
			unique_lock lock(gQueueMutex);
			gQueueCv.wait(lock, stop, [&] { return !gQueue.empty() && (!helper || gBusy > 0); });
			if (stop.stop_requested())
				break;
			segment = move(gQueue.front());
			gQueue.pop_front();
			selected = gSelectedModel;
			seq = gNextJob++;
			++gBusy;
		}
		gQueueCv.notify_all();
		const auto timestamp = CurrentTimeStamp();
		optional<TranscriptEntry> result;
		try {
			if (!ctx || loadedModel != selected) {
				ctx.reset();
				auto models = FindModels();
				if (models.empty() && !helper && EnsureDefaultModelExists(stop)) {
					models = FindModels();
				}
				auto model = models.find(selected.empty() ? kDefaultModelName : selected);
				if (selected.empty() && model == models.end())
					model = models.begin();
				if (model == models.end())
					throw runtime_error("Выбранная модель Whisper не найдена");
				SetEngineStatus("Загрузка: " + model->first);
				const auto utf8 = model->second.u8string();
				const string path(utf8.begin(), utf8.end());
				static once_flag gBackendsOnce;
				call_once(gBackendsOnce, [] { ggml_backend_load_all(); });
				auto cparams = whisper_context_default_params();
				cparams.use_gpu = true;
				LogInfo("Transcriber", string("Инициализация ") + model->first + " | " + whisper_print_system_info());
				ctx.reset(whisper_init_from_file_with_params(path.c_str(), cparams));
				if (!ctx)
					throw runtime_error("Ошибка загрузки: " + model->first);
				loadedModel = selected;
			}
			result = Recognize(ctx.get(), segment, seq, timestamp, stop);
			if (result)
				SetEngineStatus("Готов к следующей фразе");
		} catch (const exception& error) {
			SetEngineStatus(error.what());
			LogError("Transcriber", error.what());
		}

		lock_guard lock(gQueueMutex);
		--gBusy;
		gCompleted.emplace(seq, move(result));
		lock_guard entriesLock(gEntriesMutex);
		while (gCompleted.contains(gNextPublish)) {
			auto node = gCompleted.extract(gNextPublish++);
			if (node.mapped())
				gEntries.push_back(move(*node.mapped()));
			if (gEntries.size() > kMaxEntriesInUi)
				gEntries.erase(gEntries.begin());
		}
	}
#endif
}

} // namespace

void Start() {
	if (gWorkerThread.joinable()) {
		return;
	}
	SetEngineStatus("Ожидание речи");
	gWorkerThread = jthread([](stop_token stop) {
		WorkerLoop(stop, false);
	});
}

void Stop() {
	if (gWorkerThread.joinable()) {
		gWorkerThread.request_stop();
		gHelperThread.request_stop();
		gQueueCv.notify_all();
		gWorkerThread.join();
		if (gHelperThread.joinable())
			gHelperThread.join();
	}
	lock_guard lock(gQueueMutex);
	gQueue.clear();
}

void EnqueueSegment(SpeechSegment segment) {
	{
		lock_guard lock(gQueueMutex);
		// Не даём очереди бесконечно расти при пиковых нагрузках.
		if (gQueue.size() >= 16) {
			gQueue.pop_front();
		}
		if (segment.samples16k.empty())
			return;
		gQueue.push_back(move(segment));
		if (!gHelperThread.joinable() && (gBusy > 0 || gQueue.size() > 1) && !whisper_context_default_params().use_gpu)
			gHelperThread = jthread([](stop_token stop) { WorkerLoop(stop, true); });
	}
	gQueueCv.notify_all();
}

vector<string> InstalledModels() {
	vector<string> names;
	for (const auto& [name, path] : FindModels()) {
		names.push_back(name);
	}
	return names;
}

void SelectModel(const string& name) {
	lock_guard lock(gQueueMutex);
	gSelectedModel = name;
}

void SetSpeechTerms(const string& terms) {
	lock_guard lock(gTermsMutex);
	gSpeechTerms = terms;
}

void SetLanguageMode(int translationIndex) {
	gLanguageMode = translationIndex;
}

vector<TranscriptEntry> GetEntries() {
	lock_guard lock(gEntriesMutex);
	return gEntries;
}

void ClearEntries() {
	lock_guard lock(gEntriesMutex);
	gEntries.clear();
	LogInfo("Transcriber", "Лента транскрипта очищена");
}

string GetEngineStatus() {
	lock_guard queueLock(gQueueMutex);
	lock_guard lock(gStatusMutex);
	if (gBusy)
		return (gEngineStatus.starts_with("Загрузка:") || gEngineStatus.starts_with("Скачивание") ? gEngineStatus : "Распознавание") +
		       " · В работе: " + to_string(gBusy) + " · В очереди: " + to_string(gQueue.size());
	return gEngineStatus;
}

} // namespace Transcriber
