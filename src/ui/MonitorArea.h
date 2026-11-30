#pragma once

#include <windows.h>
#include "imgui.h"

// Рабочая область монитора в координатах оверлея.
inline RECT GetMonitorArea(HMONITOR monitor) {

	MONITORINFO info{};
	info.cbSize = sizeof(info);
	GetMonitorInfoW(monitor, &info);

	// rcWork учитывает место, занятое панелью задач
	POINT topLeft = {info.rcWork.left, info.rcWork.top};
	POINT bottomRight = {info.rcWork.right, info.rcWork.bottom};

	// Если слева есть ещё один монитор, начало оверлея и начало
	// основного монитора находятся в разных точках
	HWND overlay = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
	ScreenToClient(overlay, &topLeft);
	ScreenToClient(overlay, &bottomRight);

	return {topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
}

inline RECT GetPrimaryMonitorArea() {
	return GetMonitorArea(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
}
