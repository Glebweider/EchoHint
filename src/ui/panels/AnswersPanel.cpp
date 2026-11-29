#include "imgui.h"
#include "ui/MonitorArea.h"

using namespace ImGui;


/* ================= Main Render ================= */
void DrawAnswersPanel() {
	const RECT area = GetPrimaryMonitorArea();
	SetNextWindowPos({area.right - 24.0f, area.top + 84.0f}, ImGuiCond_Once, {1.0f, 0.0f});
	SetNextWindowSize(ImVec2(320.0f, 160.0f), ImGuiCond_Once);

	if (Begin("Ответы ИИ", nullptr, ImGuiWindowFlags_NoCollapse)) {
		TextDisabled("Ожидание вопроса");
		Separator();
		TextWrapped("Здесь появится ответ на вопрос.");
	}

	End();
}
