#pragma once

#include "imgui.h"
#include <filesystem>
#include <imgui_internal.h>


namespace WidgetPanel {
	inline ImFont* regularFont = nullptr;
	inline ImFont* monoFont = nullptr;
	inline ImFont* actionIconFont = nullptr;
	inline ImFont* boldFont = nullptr;

	inline constexpr ImU32 light = IM_COL32(241, 245, 249, 255);
	inline constexpr ImU32 muted = IM_COL32(148, 163, 184, 255);
	inline constexpr ImU32 text = IM_COL32(226, 232, 240, 255);

	void LoadFonts(const std::filesystem::path& directory);

	bool BeginWidgetPanel(const char* name, ImVec2 pos, ImVec2 pivot, ImVec2 size, bool layoutUnlocked);
	void EndWidgetPanel();

	float Width(const char* value, ImFont* font, float size);
	ImRect VisibleTextBounds(const char* value, ImFont* font, float size);

	void Label(ImVec2 row, float height, const char* value, ImFont* font, float size, ImU32 color,
				float centeredWidth = 0.0f);
	void Badge(ImVec2 pos, const char* value);
	bool HeaderButton(const char* label, ImVec2 pos, float width, float size);

	bool Header(const char* title, const char* badge, bool& open, bool transcript);

	bool BeginBody(const char* id, float height);
}
