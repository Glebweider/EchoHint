#include "WidgetPanel.h"
#include "core/Settings.h"
#include "ui/MonitorArea.h"
#include "ui/UiState.h"
#include "ui/Widgets.h"
#include <vector>

#include "core/AppOptions.h"

using namespace ImGui;
using namespace WidgetPanel;
using namespace std;

namespace {
	struct TranscriptItem {
		const char* source;
		const char* translation;
	};

	const vector<TranscriptItem> kDemoEntries = {
		{
			"[Zoom] \"Can we make the overlay completely click-through when pinned?\"",
			"Можем ли мы сделать оверлей полностью пропускающим клики в закрепленном режиме?"
		},
		{
			"[Zoom] \"Yes, using WS_EX_TRANSPARENT while keeping full interactivity when expanded.\"",
			"Да, используя WS_EX_TRANSPARENT, сохраняя при этом полную интерактивность в развернутом виде."
		}
	};

	void DrawDivider() {
		Dummy({0.0f, 10.0f});

		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;
		GetWindowDrawList()->AddLine(pos, {pos.x + width, pos.y}, IM_COL32(255, 255, 255, 15));

		Dummy({0.0f, 9.0f});
	}

	void DrawTranscriptEntry(const TranscriptItem& item, int index) {
		PushID(index);

		PushFont(monoFont, 15.0f);
		PushStyleColor(ImGuiCol_Text, muted);
		DrawMessage("##source", item.source);
		PopStyleColor();
		PopFont();

		Dummy({0.0f, 4.0f});

		PushStyleColor(ImGuiCol_Text, light);
		DrawMessage("##translation", item.translation);
		PopStyleColor();

		PopID();
	}

	void DrawTranscriptList(const vector<TranscriptItem>& entries) {
		for (size_t i = 0; i < entries.size(); ++i) {
			if (i > 0)
				DrawDivider();

			DrawTranscriptEntry(entries[i], static_cast<int>(i));
		}
	}
}

void DrawTranscriptPanel(UiState& state) {
	const RECT area = GetPrimaryMonitorArea();
	const ImVec2 anchor = {area.left + 24.0f, area.bottom - 24.0f};
	const ImVec2 pivot = {0.0f, 1.0f};
	const ImVec2 size = {440.0f, 220.0f};

	if (BeginWidgetPanel("Транскрипт", anchor, pivot, size, state.showMain)) {
		const bool wasOpen = state.showTranscript;
		Header("Транскрибирование", GetTranslationOption(state.translationIndex).badge, state.showTranscript, true);
		if (wasOpen != state.showTranscript)
			MarkSettingsChanged();

		if (BeginBody("##transcript", 0))
			DrawTranscriptList(kDemoEntries);

		EndChild();
	}
	EndWidgetPanel();
}
