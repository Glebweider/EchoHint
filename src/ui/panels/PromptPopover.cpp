#include "ToolbarPopover.h"
#include "PromptPopover.h"
#include "WidgetPanel.h"
#include "ScreenCapture.h"
#include <map>
#include "core/Settings.h"
#include "ui/UiState.h"
#include "ui/Widgets.h"
#include "misc/cpp/imgui_stdlib.h"
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>

using namespace ImGui;
using namespace WidgetPanel;
using namespace std;
using Microsoft::WRL::ComPtr;


namespace {
	constexpr float kMenuWidth = 340.0f;
	constexpr float kTitleSize = 17.0f;
	constexpr float kDetailSize = 15.0f;
	constexpr float kButtonHeight = 26.0f;
	constexpr ImU32 kMuted = IM_COL32(148, 163, 184, 255);

	bool Action(const char* text, float width = 0, float height = kButtonHeight) {
		if (width <= 0)
			width = ceilf(Width(text, GetFont(), GetFontSize())) + 16;

		const bool clicked = InvisibleButton(text, {width, height});
		RegisterInputItem();

		const ImVec2 pos = GetItemRectMin();
		const ImU32 background = IsItemHovered() ? IM_COL32(48, 51, 60, 255) : IM_COL32(36, 39, 47, 255);
		GetWindowDrawList()->AddRectFilled(pos, GetItemRectMax(), background, 7);
		Label(pos, height, text, GetFont(), GetFontSize(), GetColorU32(ImGuiCol_Text), width);
		return clicked;
	}

	bool DrawSectionAction(const char* title, const char* action, float buttonWidth) {
		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;

		Label(pos, kButtonHeight, title, boldFont, kTitleSize, GetColorU32(ImGuiCol_Text));
		SetCursorScreenPos({pos.x + width - buttonWidth, pos.y});
		return Action(action, buttonWidth);
	}

	void ChooseFiles(SystemPrompt& prompt) {
		ComPtr<IFileOpenDialog> dialog;
		if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(dialog.GetAddressOf()))))
			return;

		DWORD options;
		if (FAILED(dialog->GetOptions(&options)) ||
			FAILED(dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST)))
			return;

		dialog->SetTitle(L"Файлы контекста для промпта");
		HWND owner = static_cast<HWND>(GetMainViewport()->PlatformHandleRaw);
		if (FAILED(dialog->Show(owner)))
			return;

		ComPtr<IShellItemArray> items;
		DWORD count;
		if (FAILED(dialog->GetResults(items.GetAddressOf())) || FAILED(items->GetCount(&count)))
			return;

		for (DWORD i = 0; i < count; ++i) {
			ComPtr<IShellItem> item;
			PWSTR filename = nullptr;
			if (FAILED(items->GetItemAt(i, item.GetAddressOf())) ||
				FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &filename)))
				continue;

			filesystem::path path(filename);
			CoTaskMemFree(filename);
			const bool duplicate = ranges::any_of(prompt.files, [&](const auto& existing) {
				error_code error;
				return filesystem::equivalent(path, existing, error);
			});
			if (!duplicate) {
				prompt.files.push_back(move(path));
				MarkSettingsChanged();
			}
		}
	}

	struct FilePreview {
		ComPtr<ID3D11ShaderResourceView> texture;
		int width = 0;
		int height = 0;
		filesystem::file_time_type modified{};
	};

	void DrawFiles(SystemPrompt& prompt) {
		static map<filesystem::path, FilePreview> previews;
		erase_if(previews, [&](const auto& entry) {
			return ranges::find(prompt.files, entry.first) == prompt.files.end();
		});

		Separator();
		if (DrawSectionAction("Файлы контекста", "+ Добавить", Width("+ Добавить", GetFont(), GetFontSize()) + 16))
			ChooseFiles(prompt);

		if (prompt.files.empty())
			return;

		const float rowHeight = 34;
		if (BeginChild("##files", {0, min<size_t>(3, prompt.files.size()) * (rowHeight + GetStyle().ItemSpacing.y) - GetStyle().ItemSpacing.y})) {
			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(prompt.files.size()), rowHeight + GetStyle().ItemSpacing.y);
			int remove = -1;

			while (clipper.Step()) {
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
					const auto& path = prompt.files[i];
					auto [entry, added] = previews.try_emplace(path);
					auto& preview = entry->second;
					error_code error;
					const auto modified = filesystem::last_write_time(path, error);
					if (added || modified != preview.modified) {
						preview.modified = modified;
						preview.texture.Attach(LoadFilePreview(path, preview.width, preview.height));
					}

					PushID(i);
					const ImVec2 pos = GetCursorScreenPos();
					const float width = GetContentRegionAvail().x;
					InvisibleButton("##file", {width - 26, rowHeight});
					RegisterInputItem();
					const bool hovered = IsItemHovered();
					auto* draw = GetWindowDrawList();
					draw->AddRectFilled(pos, {pos.x + width, pos.y + rowHeight}, IM_COL32(255,255,255,15), 10);

					const auto utf8 = path.filename().u8string();
					const string name(utf8.begin(), utf8.end());
					float left = pos.x + 8;
					if (preview.texture) {
						const float scale = min(42.f / preview.width, 26.f / preview.height);
						const ImVec2 size(preview.width * scale, preview.height * scale);
						const ImVec2 start(left + (42 - size.x) / 2, pos.y + (rowHeight - size.y) / 2);
						draw->AddImageRounded(reinterpret_cast<ImTextureID>(preview.texture.Get()), start,
							{start.x + size.x, start.y + size.y}, {0,0}, {1,1}, IM_COL32_WHITE, 5);
						left += 50;
					}

					draw->PushClipRect({left, pos.y}, {pos.x + width - 30, pos.y + rowHeight}, true);
					Label({left, pos.y}, rowHeight, name.c_str(), GetFont(), GetFontSize(), GetColorU32(ImGuiCol_Text));
					draw->PopClipRect();
					if (hovered) {
						BeginTooltip();
						TextUnformatted(name.c_str());
						if (preview.texture)
							Image(preview.texture.Get(), {float(preview.width), float(preview.height)});
						EndTooltip();
					}

					SameLine(0, 0);
					if (Action("×", 26, rowHeight))
						remove = i;
					PopID();
				}
			}
			if (remove >= 0) {
				prompt.files.erase(prompt.files.begin() + remove);
				MarkSettingsChanged();
			}
		}
		EndChild();
	}

	void DrawPresets(PromptLibrary& library) {
		constexpr float kCardPadding = 10.0f;
		constexpr float kLineGap = 4.0f;
		constexpr float kCardSpace = 2 * kCardPadding + kLineGap;
		constexpr float kListGap = 6.0f;

		const float width = GetContentRegionAvail().x - GetStyle().ScrollbarSize - 20;
		float listHeight = 0;
		for (const auto& prompt : library.items) {
			listHeight += boldFont->CalcTextSizeA(kTitleSize, FLT_MAX, width, prompt.title.c_str()).y
				+ GetFont()->CalcTextSizeA(kDetailSize, FLT_MAX, width, prompt.summary.c_str()).y + kCardSpace + kListGap;
			if (listHeight >= 224)
				break;
		}

		if (BeginChild("##presets", {0, min(listHeight - kListGap, 224.f)})) {
			PushStyleVar(ImGuiStyleVar_ItemSpacing, {GetStyle().ItemSpacing.x, kListGap});
			for (size_t i = 0; i < library.items.size(); ++i) {
				const auto& prompt = library.items[i];
				const float titleHeight = boldFont->CalcTextSizeA(kTitleSize, FLT_MAX, width, prompt.title.c_str()).y;
				const float bodyHeight = GetFont()->CalcTextSizeA(kDetailSize, FLT_MAX, width, prompt.summary.c_str()).y;

				PushID(static_cast<int>(i));
				const bool clicked = InvisibleButton("##preset", {GetContentRegionAvail().x, titleHeight + bodyHeight + kCardSpace});
				RegisterInputItem();
				const ImVec2 pos = GetItemRectMin();
				const ImVec2 end = GetItemRectMax();
				const bool active = library.selected == i;
				auto* draw = GetWindowDrawList();
				draw->AddRectFilled(pos, end, active ? IM_COL32(39,42,49,255) :
					IM_COL32(255,255,255, IsItemHovered() ? 22 : 10), 10);
				draw->AddRect(pos, end, active ? IM_COL32(72,76,85,255) : IM_COL32(255,255,255,24), 10);
				draw->AddText(boldFont, kTitleSize, {pos.x + 10, pos.y + kCardPadding}, IM_COL32_WHITE,
					prompt.title.c_str(), nullptr, width);
				draw->AddText(GetFont(), kDetailSize, {pos.x + 10, pos.y + kCardPadding + titleHeight + kLineGap}, kMuted,
					prompt.summary.c_str(), nullptr, width);
				PopID();

				if (clicked) {
					library.selected = i;
					MarkSettingsChanged();
				}
			}
			PopStyleVar();
		}
		EndChild();
	}

	void DrawLibraryEditor(PromptLibrary& library) {
		static string title;
		static string summary;
		static bool creating;

		if (Action("+ Промпт")) {
			creating = true;
			title.clear();
			summary.clear();
			OpenPopup("##edit");
		}
		SameLine();
		if (Action("Изменить")) {
			creating = false;
			title = library.items[library.selected].title;
			summary = library.items[library.selected].summary;
			OpenPopup("##edit");
		}

		SetNextWindowSize({kMenuWidth, 0});
		if (!BeginPopup("##edit"))
			return;

		RegisterInputWindow();
		TextUnformatted("Название");
		SetNextItemWidth(-FLT_MIN);
		InputText("##title", &title);
		RegisterInputItem();
		TextUnformatted("Описание");
		InputTextMultiline("##summary", &summary, {-FLT_MIN, 70}, ImGuiInputTextFlags_WordWrap);
		RegisterInputItem();

		BeginDisabled(title.find_first_not_of(" \r\n\t") == string::npos);
		if (Action("Сохранить")) {
			if (creating) {
				library.selected = library.items.size();
				library.items.emplace_back();
			}
			library.items[library.selected].title = title;
			library.items[library.selected].summary = summary;
			MarkSettingsChanged();
			CloseCurrentPopup();
		}
		EndDisabled();
		if (!creating && library.items.size() > 1) {
			SameLine();
			if (Action("Удалить")) {
				library.items.erase(library.items.begin() + library.selected);
				library.selected = min(library.selected, library.items.size() - 1);
				MarkSettingsChanged();
				CloseCurrentPopup();
			}
		}
		EndPopup();
	}

	void DrawPromptContent(UiState& state) {
		auto& library = state.prompts;
		if (DrawSectionAction("Системный промпт", "×", kButtonHeight))
			CloseCurrentPopup();
		Separator();

		DrawPresets(library);
		DrawLibraryEditor(library);

		auto& prompt = library.items[library.selected];
		PushStyleVar(ImGuiStyleVar_ItemSpacing, {GetStyle().ItemSpacing.x, 5});
		TextUnformatted("Инструкция для модели");
		PopStyleVar();
		PushID(static_cast<int>(library.selected));
		if (InputTextMultiline("##instruction", &prompt.instruction, {-FLT_MIN, GetTextLineHeight() * 3 + GetStyle().FramePadding.y * 2},
			ImGuiInputTextFlags_WordWrap))
			MarkSettingsChanged();
		RegisterInputItem();
		PopID();
		DrawFiles(prompt);
	}
}

void DrawPromptMenu(UiState& state) {
	auto& library = state.prompts;
	string caption = library.items[library.selected].title;
	if (caption == "Технический ассистент")
		caption = "Тех. ассистент";
	else if (caption == "Переводчик и резюме")
		caption = "Переводчик";

	const char* end;
	GetFont()->CalcTextSizeA(16.5f, 240, 0, caption.c_str(), nullptr, &end);
	if (*end)
		caption = caption.substr(0, end - caption.c_str()) + "…";

	PushID("prompt-menu");
	if (DrawToolbarButton(caption.c_str(), ToolbarIcon::Document, ToolbarStyle::Normal, ToolbarMark::Arrow))
		OpenPopup("popoverPrompt");

	DrawToolbarPopover("popoverPrompt", state, DrawPromptContent);
	PopID();
}
