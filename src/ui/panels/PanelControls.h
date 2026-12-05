#pragma once

#include "imgui.h"
#include "ui/Widgets.h"
#include <algorithm>
#include <cmath>
#include <span>

namespace PanelControls {
	using namespace ImGui;
	using std::span, std::max, std::min;

	void DrawSectionDivider();
	void DrawPanelText(ImVec2 position, const char* text, float size, ImU32 color);
	void DrawMenuCaption(const char* text);
	bool DrawMenuRow(const char* name, const char* detail, bool selected);
	bool DrawComboBox(const char* id, const char* preview, float width);

	template <typename T> float CalcComboWidth(span<const T> items, float minWidth = 0.0f) {
		float maxTextWidth = 0.0f;
		for (const T& item : items) {
			const float w = GetFont()->CalcTextSizeA(17.0f, FLT_MAX, 0.0f, item.label).x;
			maxTextWidth = max(maxTextWidth, w);
		}

		return max(minWidth, ceil(maxTextWidth + 38.0f));
	}

	template <typename T> void DrawSelectPopup(const char* popupId, ImVec2 anchor, float width, span<const T> items,
												int& currentIndex, void (*onChanged)()) {
		SetNextWindowPos(anchor);
		SetNextWindowSize({min(GetMainViewport()->WorkSize.x, CalcComboWidth(items, width)), 0.0f});

		if (BeginPopup(popupId, ImGuiWindowFlags_NoMove)) {
			RegisterInputWindow();
			for (size_t i = 0; i < items.size(); ++i) {
				const int idx = static_cast<int>(i);
				PushID(idx);
				if (DrawMenuRow(items[i].label, "", currentIndex == idx)) {
					currentIndex = idx;
					if (onChanged)
						onChanged();
					CloseCurrentPopup();
				}
				PopID();
			}
			EndPopup();
		}
	}
}
