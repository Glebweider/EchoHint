#pragma once

#include <windows.h>
#include "imgui.h"

// Возвращает рабочую область монитора (без панели задач) в координатах окна оверлея.
inline RECT GetMonitorArea(HMONITOR monitor) {
	MONITORINFO info{};
	info.cbSize = sizeof(info);
	GetMonitorInfoW(monitor, &info);

	POINT topLeft = {info.rcWork.left, info.rcWork.top};
	POINT bottomRight = {info.rcWork.right, info.rcWork.bottom};

	// Если слева есть второй монитор, экранные координаты и координаты оверлея не совпадают.
	HWND overlay = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
	ScreenToClient(overlay, &topLeft);
	ScreenToClient(overlay, &bottomRight);

	return {topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
}

inline RECT GetPrimaryMonitorArea() {
	return GetMonitorArea(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
}
