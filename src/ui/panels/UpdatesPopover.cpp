#include "core/Log.h"
#include "UpdatesPopover.h"
#include "ToolbarPopover.h"
#include "WidgetPanel.h"
#include "core/AppOptions.h"
#include "ui/UiState.h"
#include "ui/Widgets.h"
#include "core/AppConfig.h"
#include <windows.h>
#include <shellapi.h>
#include <string_view>
#include <string>

using namespace ImGui;
using namespace WidgetPanel;
using namespace AppConfig;
using namespace std;


namespace {
	constexpr ImU32 kSky = IM_COL32(148, 217, 247, 255);
	constexpr ImU32 kBlueBorder = IM_COL32(40, 82, 102, 255);

	const Release& SelectedRelease(const UiState& state) {
		return string_view(GetUpdateChannel(state.updateChannel).id) == "beta" ? kBeta : kStable;
	}

	void DrawHeader(const OptionItem& channel) {
		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;
		const char* title = "Доступно обновление";
		Label(pos, 20, title, boldFont, 17, light);

		const bool beta = string_view(channel.id) == "beta";
		const ImVec2 badge(pos.x + Width(title, boldFont, 17) + 8, pos.y);
		const float badgeWidth = Width(channel.badge, monoFont, 14) + 12;
		GetWindowDrawList()->AddRectFilled(badge, {badge.x + badgeWidth, badge.y + 20},
											beta ? IM_COL32(62, 48, 27, 255) : IM_COL32(22, 44, 58, 255), 5);
		Label(badge, 20, channel.badge, monoFont, 14,
			beta ? IM_COL32(250, 203, 112, 255) : kSky, badgeWidth);

		if (HeaderButton("×", {pos.x + width - 24, pos.y}, 24, 17))
			CloseCurrentPopup();

		SetCursorScreenPos(pos);
		Dummy({width, 20});
		Separator();
	}

	void DrawCurrentBuild() {
		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;
		const ImVec2 end(pos.x + width, pos.y + 30);
		auto* draw = GetWindowDrawList();

		draw->AddRectFilled(pos, end, IM_COL32(26, 28, 35, 255), 8);
		draw->AddRect(pos, end, IM_COL32(46, 49, 57, 255), 8);
		Label({pos.x + 10, pos.y}, 30, "Текущая сборка", regularFont, 16, muted);

		const char* version = kClientVersion;
		Label({end.x - 10 - Width(version, monoFont, 15), pos.y}, 30, version, monoFont, 15, text);
		Dummy({width, 30});
	}

	void DrawReleaseCard(const Release& release) {
		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;
		constexpr float kCardPadding = 11.0f;
		const float inner = width - 2 * kCardPadding;
		const string title = string("Новая версия: ") + release.version;
		auto* draw = GetWindowDrawList();

		ImDrawListSplitter layers;
		layers.Split(draw, 2);
		layers.SetCurrentChannel(draw, 1);

		Label({pos.x + kCardPadding, pos.y + 7}, 22, title.c_str(), boldFont, 17, kSky);
		Label({pos.x + width - kCardPadding - Width(release.packageSize, monoFont, 14), pos.y + 7},
			22, release.packageSize, monoFont, 14, kSky);

		float y = pos.y + 35;
		for (const char* note : kReleaseNotes) {
			draw->AddCircleFilled({pos.x + kCardPadding + 2, y + 8}, 2, kSky);
			draw->AddText(regularFont, 16, {pos.x + kCardPadding + 15, y}, text, note, nullptr, inner - 15);
			y += regularFont->CalcTextSizeA(16, FLT_MAX, inner - 15, note).y + 5;
		}

		SetCursorScreenPos({pos.x + kCardPadding, y + 3});
		const bool clicked = InvisibleButton("##install", {inner, 28});
		RegisterInputItem();
		
		const ImVec2 button = GetItemRectMin();
		draw->AddRectFilled(button, GetItemRectMax(),
							IsItemHovered() ? IM_COL32(106, 203, 240, 255) : IM_COL32(66, 173, 218, 255), 8);
		
		const string action = string("Страница загрузки ") + release.version;
		Label(button, 28, action.c_str(), boldFont, 16, IM_COL32(13, 26, 36, 255), inner);

		const bool configured = wstring_view(kUpdateUrl).starts_with(L"https://");
		const ImGuiID noticeId = GetID("##package_unavailable");
		auto* storage = GetStateStorage();
		
		if (IsWindowAppearing())
			storage->SetBool(noticeId, false);
		if (clicked) {
			const bool opened = configured;
			storage->SetBool(noticeId, !opened);
		}

		float bottom = GetItemRectMax().y + kCardPadding;
		if (storage->GetBool(noticeId)) {
			const char* notice = configured
									? "Не удалось открыть страницу загрузки."
									: "Источник пакетов обновления ещё не настроен.";
			draw->AddText(regularFont, 15, {pos.x + kCardPadding, bottom}, muted, notice, nullptr, inner);
			bottom += regularFont->CalcTextSizeA(15, FLT_MAX, inner, notice).y + 8;
		}

		layers.SetCurrentChannel(draw, 0);
		draw->AddRectFilled(pos, {pos.x + width, bottom}, IM_COL32(18, 33, 44, 255), 10);
		draw->AddRect(pos, {pos.x + width, bottom}, kBlueBorder, 10);
		layers.Merge(draw);

		SetCursorScreenPos(pos);
		Dummy({width, bottom - pos.y});
	}

	void DrawUpdatesContent(UiState& state) {
	if (IsWindowAppearing())
		LogInfo("UpdateUI", "Окно открыто");
		
		DrawHeader(GetUpdateChannel(state.updateChannel));
		DrawCurrentBuild();
		DrawReleaseCard(SelectedRelease(state));
	}
}

void DrawUpdatesMenu(UiState& state) {
	if (!state.hasUpdate && !IsPopupOpen("popoverUpdates"))
		return;

	const string caption = string("Обновить ") + SelectedRelease(state).version;
	if (DrawToolbarButton(caption.c_str(), ToolbarIcon::Download, ToolbarStyle::Update, ToolbarMark::BlueDot))
		OpenPopup("popoverUpdates");

	DrawToolbarPopover("popoverUpdates", state, DrawUpdatesContent);
}
