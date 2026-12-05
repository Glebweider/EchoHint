#include "ui/panels/TranscriptPanel.h"
#include "core/AppOptions.h"
#include "ui/panels/AnswersPanel.h"
#include "core/AudioCapture.h"
#include "core/Log.h"
#include "core/Settings.h"
#include "core/Transcriber.h"
#include "ui/MonitorArea.h"
#include "ui/UiState.h"
#include "ui/Widgets.h"
#include "ui/panels/WidgetPanel.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace ImGui;
using namespace WidgetPanel;
using namespace std;

namespace {

ImU32 SpeakerColor(int speakerId) {
	switch ((speakerId - 1) % 4) {
		case 0:  return IM_COL32(52, 211, 153, 255);  // Изумрудный (Спикер 1)
		case 1:  return IM_COL32(96, 165, 250, 255);  // Голубой (Спикер 2)
		case 2:  return IM_COL32(251, 191, 36, 255);  // Янтарный (Спикер 3)
		default: return IM_COL32(192, 132, 252, 255); // Сиреневый (Спикер 4)
	}
}

void DrawDivider() {
	Dummy({0.0f, 8.0f});
	const ImVec2 pos = GetCursorScreenPos();
	const float width = GetContentRegionAvail().x;
	GetWindowDrawList()->AddLine(pos, {pos.x + width, pos.y}, IM_COL32(255, 255, 255, 15));
	Dummy({0.0f, 8.0f});
}

void DrawTranscriptEntry(const TranscriptEntry& item, int index, UiState& state) {
	PushID(index);

	const string header = "[" + item.speakerLabel + "]  " + item.timestamp;
	PushFont(monoFont, 14.0f);
	PushStyleColor(ImGuiCol_Text, SpeakerColor(item.speakerId));
	TextUnformatted(header.c_str());
	PopStyleColor();
	PopFont();

	Dummy({0.0f, 3.0f});

	PushFont(regularFont, 16.5f);
	PushStyleColor(ImGuiCol_Text, light);
	DrawMessage("##text", item.text.c_str());
	PopStyleColor();
	PopFont();

	BeginDisabled(IsChatRequestPending());
	const bool ask = SmallButton("Ответить с ИИ");
	RegisterInputItem();
	EndDisabled();
	if (ask)
		AskAboutTranscript(item.text, state);

	PopID();
}

} // namespace

void DrawTranscriptPanel(UiState& state) {
	const RECT area = GetPrimaryMonitorArea();
	const ImVec2 anchor = {area.left + 24.0f, area.bottom - 24.0f};
	const ImVec2 pivot = {0.0f, 1.0f};
	const ImVec2 size = {440.0f, 220.0f};

	static size_t prevEntryCount = 0;
	static bool followingLatest = true;

	if (BeginWidgetPanel("Транскрипт", anchor, pivot, size, state.showMain)) {
		const bool wasOpen = state.showTranscript;
		const bool clearClicked = Header("Транскрибирование", GetTranslationOption(state.translationIndex).badge,
		                                 state.showTranscript, true);
		if (wasOpen != state.showTranscript) {
			LogInfo("TranscriptUI", state.showTranscript ? "Панель открыта" : "Панель скрыта");
			MarkSettingsChanged();
		}
		if (clearClicked) {
			Transcriber::ClearEntries();
			prevEntryCount = 0;
		}

		PushFont(regularFont, 15.5f);
		TextWrapped("%s", Transcriber::GetEngineStatus().c_str());
		PopFont();

		if (BeginBody("##transcript", 0.0f)) {
			const vector<TranscriptEntry> entries = Transcriber::GetEntries();
			if (entries.empty()) {
				const string audioStatus = AudioCapture::GetStatusText();
				PushFont(regularFont, 15.5f);
				PushStyleColor(ImGuiCol_Text, muted);
				TextWrapped("%s", audioStatus.c_str());
				PopStyleColor();
				PopFont();
			} else {
				for (size_t i = 0; i < entries.size(); ++i) {
					if (i > 0)
						DrawDivider();
					DrawTranscriptEntry(entries[i], static_cast<int>(i), state);
				}

				const bool hasNew = entries.size() != prevEntryCount;
				prevEntryCount = entries.size();

				followingLatest = (GetScrollY() >= GetScrollMaxY() - 4.0f);
				if (hasNew && followingLatest && GetIO().MouseWheel == 0.0f) {
					SetScrollHereY(1.0f);
				}
			}
		}

		EndChild();
	}
	EndWidgetPanel();
}
