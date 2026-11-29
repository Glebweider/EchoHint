#pragma once

#include <windows.h>
#include "imgui.h"

// Рабочая область основного монитора в координатах
inline RECT GetPrimaryMonitorArea() {
	// В Windows точка (0, 0) находится на основном мониторе
	HMONITOR monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);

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
