#include "imgui.h"
#include "ui/MonitorArea.h"

using namespace ImGui;


/* ================= Main Render ================= */
void DrawTranscriptPanel() {
	const RECT area = GetPrimaryMonitorArea();
	SetNextWindowPos({area.left + 24.0f, area.bottom - 24.0f}, ImGuiCond_Once, {0.0f, 1.0f});
	SetNextWindowSize(ImVec2(360.0f, 145.0f), ImGuiCond_Once);

	if (Begin("Транскрипт", nullptr, ImGuiWindowFlags_NoCollapse)) {
		TextDisabled("Ожидание речи");
		Separator();
		TextWrapped("Здесь появится текст разговора.");
	}

	End();
}
