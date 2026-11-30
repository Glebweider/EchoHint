#include "core/ChatClient.h"
#include <future>
#include "WidgetPanel.h"
#include "core/AppOptions.h"
#include "core/Settings.h"
#include "imgui_internal.h"
#include "ui/MonitorArea.h"
#include "ui/UiState.h"
#include "ui/Widgets.h"
#include <string>
#include <vector>
#include "ScreenCapture.h"


using namespace ImGui;
using namespace WidgetPanel;
using namespace std;


namespace {
	constexpr float kPromptBarHeight = 30.0f;
	constexpr float kComposerHeight = 51.0f;
	constexpr float kChipHeight = 36.0f;
	constexpr float kChipGap = 6.0f;
	constexpr float kActionBtnWidth = 36.0f;
	constexpr float kActionBtnHeight = 30.0f;
	constexpr float kActionBtnRounding = 12.0f;

	struct AnswerItem {
		string model;
		string latency;
		string message;
	};

	struct PromptInfo {
		const char* title;
		const char* filesBadge;
	};

	vector<AnswerItem> answers;
	future<string> pendingAnswer;
	string pendingModel;
	char promptBuffer[1024]{};
	string sentText;
	vector<vector<unsigned char>> sentImages;

	void CollectAnswer(UiState& state) {
		if (!pendingAnswer.valid() || pendingAnswer.wait_for(chrono::seconds(0)) != future_status::ready)
			return;

		try {
			string reply = pendingAnswer.get();
			answers.push_back({pendingModel, "", move(reply)});
			if (sentText == promptBuffer)
				promptBuffer[0] = '\0';
			for (auto& image : state.pendingImages) {
				if (find(sentImages.begin(), sentImages.end(), image.pngBytes) != sentImages.end())
					image.removeAfterRender = true;
			}
		} catch (const exception& error) {
			answers.push_back({pendingModel, "Ошибка", error.what()});
		} catch (...) {
			answers.push_back({pendingModel, "Ошибка", "Не удалось обработать ответ сервера."});
		}
		sentImages.clear();
	}

	void DrawPaperclipIcon(ImDrawList* draw, ImVec2 origin, ImU32 color) {
		auto pt = [origin](float x, float y) {
			return ImVec2(origin.x + x, origin.y + y);
		};

		draw->PathLineTo(pt(9.0f, 3.0f));
		draw->PathLineTo(pt(4.0f, 8.0f));
		draw->PathBezierCubicCurveTo(pt(2.0f, 10.0f), pt(5.0f, 13.0f), pt(7.0f, 11.0f));
		draw->PathLineTo(pt(12.0f, 6.0f));
		draw->PathBezierCubicCurveTo(pt(16.0f, 2.0f), pt(10.0f, -2.0f), pt(7.0f, 1.0f));
		draw->PathLineTo(pt(1.0f, 7.0f));
		draw->PathBezierCubicCurveTo(pt(-3.0f, 12.0f), pt(4.0f, 18.0f), pt(9.0f, 13.0f));
		draw->PathLineTo(pt(14.0f, 8.0f));
		draw->PathStroke(color, 0, 1.3f);
	}

	void DrawPromptBar(const PromptInfo& info) {
		const ImVec2 pos = GetCursorScreenPos();
		const float right = GetWindowPos().x + GetWindowWidth();
		ImDrawList* draw = GetWindowDrawList();

		draw->AddRectFilled(pos, {right, pos.y + kPromptBarHeight}, IM_COL32(255, 255, 255, 5));
		draw->AddLine({pos.x, pos.y + kPromptBarHeight - 1.0f}, {right, pos.y + kPromptBarHeight - 1.0f},
					IM_COL32(255, 255, 255, 13));

		const float badgeX = right - 26.0f - Width(info.filesBadge, monoFont, 14.0f);
		Badge({badgeX, pos.y + 5.0f}, info.filesBadge);

		draw->PushClipRect(pos, {badgeX - 8.0f, pos.y + kPromptBarHeight}, true);
		Label({pos.x + 14.0f, pos.y}, kPromptBarHeight, "Промпт:", regularFont, 16.0f, muted);
		Label({pos.x + 20.0f + Width("Промпт:", regularFont, 16.0f), pos.y}, kPromptBarHeight,
			info.title, regularFont, 16.0f, text);
		draw->PopClipRect();

		Dummy({1.0f, kPromptBarHeight});
	}

	void DrawAnswerCard(const AnswerItem& item, int index) {
		PushID(index);

		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;
		const float innerWidth = ImMax(1.0f, width - 22.0f);
		const ImVec2 textStart(pos.x + 11.0f, pos.y + 32.0f);

		ImDrawList* draw = GetWindowDrawList();
		ImDrawListSplitter layers;
		layers.Split(draw, 2);

		layers.SetCurrentChannel(draw, 1);
		Label({pos.x + 11.0f, pos.y + 5.0f}, 24.0f, item.model.c_str(), monoFont, 14.0f, muted);
		Label({pos.x + width - 11.0f - Width(item.latency.c_str(), monoFont, 14.0f), pos.y + 5.0f}, 24.0f,
			item.latency.c_str(), monoFont, 14.0f, muted);

		SetCursorScreenPos(textStart);
		const float textHeight = CalcTextSize(item.message.c_str(), nullptr, false, innerWidth).y + 1.0f;

		PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 0.0f});
		PushStyleColor(ImGuiCol_FrameBg, 0u);
		InputTextMultiline("##answer", const_cast<char*>(item.message.c_str()), item.message.size() + 1,
							{innerWidth, textHeight}, ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
		PopStyleColor();
		PopStyleVar();

		RegisterInputItem();
		const float bottom = GetItemRectMax().y + 11.0f;

		layers.SetCurrentChannel(draw, 0);
		draw->AddRectFilled(pos, {pos.x + width, bottom}, IM_COL32(255, 255, 255, 10), kActionBtnRounding);
		draw->AddRect(pos, {pos.x + width, bottom}, IM_COL32(255, 255, 255, 20), kActionBtnRounding);
		layers.Merge(draw);

		SetCursorScreenPos(pos);
		Dummy({width, bottom - pos.y});

		PopID();
	}

	bool DrawAttachButton(ImVec2 pos) {
		SetCursorScreenPos(pos);
		const bool clicked = InvisibleButton("##attach", {kActionBtnWidth, kActionBtnHeight});
		RegisterInputItem();

		const bool hovered = IsItemHovered();
		ImDrawList* draw = GetWindowDrawList();
		draw->AddRectFilled(GetItemRectMin(), GetItemRectMax(),
							IM_COL32(255, 255, 255, hovered ? 38 : 13), kActionBtnRounding);
		draw->AddRect(GetItemRectMin(), GetItemRectMax(), IM_COL32(255, 255, 255, 26), kActionBtnRounding);

		DrawPaperclipIcon(draw, {pos.x + 11.0f, pos.y + 7.0f}, text);

		if (hovered)
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}

	bool DrawPromptInput(ImVec2 pos, float width, char* buffer, size_t bufferSize) {
		SetCursorScreenPos(pos);

		const char* hint = "Запрос или перетащите файлы...";
		const ImRect ink = VisibleTextBounds(buffer[0] ? buffer : hint, GetFont(), GetFontSize());
		const float paddingY = IM_ROUND(kActionBtnHeight * 0.5f - ink.GetCenter().y);

		PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
		PushStyleVar(ImGuiStyleVar_FramePadding, {12.0f, paddingY});
		PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 89));
		PushStyleColor(ImGuiCol_Border, IM_COL32(255, 255, 255, 26));

		const bool submitted = InputTextEx("##prompt", hint, buffer, static_cast<int>(bufferSize),
											{width, kActionBtnHeight}, ImGuiInputTextFlags_EnterReturnsTrue);
		RegisterInputItem();

		PopStyleColor(2);
		PopStyleVar(2);

		return submitted;
	}

	bool DrawSendButton(ImVec2 pos) {
		SetCursorScreenPos(pos);
		const bool clicked = InvisibleButton("##send", {kActionBtnWidth, kActionBtnHeight});
		RegisterInputItem();

		const bool hovered = IsItemHovered();
		GetWindowDrawList()->AddRectFilled(GetItemRectMin(), GetItemRectMax(),
											IM_COL32(255, 255, 255, hovered ? 38 : 26), kActionBtnRounding);
		Label(GetItemRectMin(), kActionBtnHeight, "→", regularFont, 18.0f, light, kActionBtnWidth);

		if (hovered)
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}

	float CalcAttachmentsHeight(const UiState& state, float availableWidth) {
		if (state.pendingImages.empty())
			return 0.0f;

		int rows = 1;
		float currentX = 0.0f;
		for (const AttachedImage& img : state.pendingImages) {
			const float leftPad = img.texture ? 38.0f : 8.0f;
			const float chipWidth = GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, img.name.c_str()).x + leftPad +
				24.0f;
			if (currentX > 0.0f && currentX + chipWidth > availableWidth) {
				++rows;
				currentX = 0.0f;
			}
			currentX += chipWidth + kChipGap;
		}

		return 8.0f + rows * kChipHeight + (rows - 1) * kChipGap;
	}

	float DrawAttachmentsBar(UiState& state, ImVec2 pos, float availableWidth) {
		if (state.pendingImages.empty())
			return 0.0f;

		ImDrawList* draw = GetWindowDrawList();
		const ImDrawListFlags oldFlags = draw->Flags;
		draw->Flags |= ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;

		float x = pos.x + 10.0f;
		float y = pos.y + 8.0f;
		const float maxX = pos.x + 10.0f + availableWidth;

		for (size_t i = 0; i < state.pendingImages.size(); ++i) {
			const AttachedImage& img = state.pendingImages[i];
			PushID(static_cast<int>(i));

			const float leftPad = img.texture ? 38.0f : 8.0f;
			const float chipWidth = GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, img.name.c_str()).x + leftPad +
				24.0f;
			if (x > pos.x + 10.0f && x + chipWidth > maxX) {
				x = pos.x + 10.0f;
				y += kChipHeight + kChipGap;
			}

			const ImVec2 chipPos = {x, y};
			draw->AddRectFilled(chipPos, {chipPos.x + chipWidth, chipPos.y + kChipHeight}, IM_COL32(16, 185, 129, 28),
								8.0f);
			draw->AddRect(chipPos, {chipPos.x + chipWidth, chipPos.y + kChipHeight}, IM_COL32(16, 185, 129, 75), 8.0f);

			if (img.texture) {
				draw->AddImageRounded(
					reinterpret_cast<ImTextureID>(img.texture),
					{chipPos.x + 4.0f, chipPos.y + 4.0f},
					{chipPos.x + 32.0f, chipPos.y + 32.0f},
					{0.0f, 0.0f}, {1.0f, 1.0f}, IM_COL32_WHITE, 5.0f
				);
			}

			draw->AddText(GetFont(), 14.0f, {chipPos.x + leftPad, chipPos.y + 11.0f}, IM_COL32(167, 243, 208, 255),
						img.name.c_str());

			SetCursorScreenPos(chipPos);
			InvisibleButton("##preview_img", {chipWidth - 20.0f, kChipHeight});
			RegisterInputItem();

			if (IsItemHovered() && img.texture) {
				const float scale = std::min(1.0f, 280.0f / static_cast<float>(img.width));
				BeginTooltip();
				Image(img.texture, {img.width * scale, img.height * scale});
				EndTooltip();
			}

			SetCursorScreenPos({chipPos.x + chipWidth - 20.0f, chipPos.y});
			const bool removed = InvisibleButton("##remove_img", {20.0f, kChipHeight});
			RegisterInputItem();

			const bool hovered = IsItemHovered();
			if (hovered)
				SetMouseCursor(ImGuiMouseCursor_Hand);

			const ImVec2 xCenter = {chipPos.x + chipWidth - 11.0f, chipPos.y + kChipHeight * 0.5f};
			const ImU32 xColor = hovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(52, 211, 153, 210);
			draw->AddLine({xCenter.x - 3.5f, xCenter.y - 3.5f}, {xCenter.x + 3.5f, xCenter.y + 3.5f}, xColor, 1.4f);
			draw->AddLine({xCenter.x + 3.5f, xCenter.y - 3.5f}, {xCenter.x - 3.5f, xCenter.y + 3.5f}, xColor, 1.4f);

			if (removed) {
				state.pendingImages[i].removeAfterRender = true;
				PopID();
				break;
			}

			x += chipWidth + kChipGap;
			PopID();
		}

		draw->Flags = oldFlags;
		return (y - pos.y) + kChipHeight;
	}

	void DrawComposer(UiState& state) {
		const ImVec2 pos = GetCursorScreenPos();
		const float windowWidth = GetWindowWidth();
		const float right = GetWindowPos().x + windowWidth;
		GetWindowDrawList()->AddLine(pos, {right, pos.y}, IM_COL32(255, 255, 255, 18));

		const float attachmentsHeight = DrawAttachmentsBar(state, pos, windowWidth - 20.0f);
		const float rowY = pos.y + attachmentsHeight + 11.0f;
		const float inputLeft = pos.x + 52.0f;
		const float sendX = right - 46.0f;
		const float inputWidth = sendX - 6.0f - inputLeft;


		if (DrawAttachButton({pos.x + 10.0f, rowY})) {
			// TODO: открытие диалога выбора файлов
		}

		const bool enterPressed = DrawPromptInput({inputLeft, rowY}, inputWidth, promptBuffer, sizeof(promptBuffer));
		BeginDisabled(pendingAnswer.valid());
		const bool sendClicked = DrawSendButton({sendX, rowY});
		EndDisabled();

		if (!pendingAnswer.valid() && (enterPressed || sendClicked) && (promptBuffer[0] || !state.pendingImages.empty())) {
			const auto& prompt = state.prompts.items[state.prompts.selected];
			ChatRequest request;
			request.local = state.modelIndex == 0;
			request.model = request.local ? state.localModel : GetAiModel(state.modelIndex).id;
			if (!request.local)
				request.token = state.apiTokens["deepseek"];
			request.question = promptBuffer;
			request.instruction = prompt.instruction;
			request.files = prompt.files;
			for (auto& image : state.pendingImages) {
				if (!image.removeAfterRender)
					request.images.push_back(image.pngBytes);
			}
			sentText = promptBuffer;
			sentImages = request.images;
			pendingModel = request.model;
			pendingAnswer = async(launch::async, RequestChatAnswer, move(request));
		}
	}
}

void DrawAnswersPanel(UiState& state) {
	CollectAnswer(state);
	const RECT area = GetPrimaryMonitorArea();
	const ImVec2 anchor = {area.right - 24.0f, area.top + 84.0f};
	const ImVec2 pivot = {1.0f, 0.0f};
	const ImVec2 size = {380.0f, 420.0f};

	if (BeginWidgetPanel("Ответы ИИ", anchor, pivot, size, state.showMain)) {
		const bool wasOpen = state.showAnswers;
		Header("Ответы нейросети", GetAiModel(state.modelIndex).badge, state.showAnswers, false);
		if (wasOpen != state.showAnswers)
			MarkSettingsChanged();

		const auto& prompt = state.prompts.items[state.prompts.selected];
		const size_t count = prompt.files.size();
		const bool teens = count % 100 >= 11 && count % 100 <= 14;
		const char* suffix = !teens && count % 10 == 1 ? " файл" :
			!teens && count % 10 >= 2 && count % 10 <= 4 ? " файла" : " файлов";
		const string filesBadge = to_string(count) + suffix;
		DrawPromptBar({prompt.title.c_str(), filesBadge.c_str()});

		const float attachmentsHeight = CalcAttachmentsHeight(state, GetWindowWidth() - 20.0f);
		if (BeginBody("##answers", -(kComposerHeight + attachmentsHeight))) {
			if (pendingAnswer.valid())
				TextDisabled("Модель отвечает…");
			for (size_t i = 0; i < answers.size(); ++i) {
				if (i > 0)
					Dummy({0.0f, 8.0f});

				DrawAnswerCard(answers[i], static_cast<int>(i));
			}
		}
		EndChild();

		DrawComposer(state);
	}

	EndWidgetPanel();
}
