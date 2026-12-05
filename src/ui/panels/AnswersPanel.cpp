#include "ui/panels/AnswersPanel.h"
#include "core/AppOptions.h"
#include "core/ChatClient.h"
#include "core/ChatHistory.h"
#include "core/Log.h"
#include "core/Settings.h"
#include "platform/WinUtils.h"
#include "ui/MonitorArea.h"
#include "ui/UiState.h"
#include "ui/Widgets.h"
#include "ui/panels/MarkdownView.h"
#include "ui/panels/ScreenCapture.h"
#include "ui/panels/WidgetPanel.h"

#include "imgui_internal.h"
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace {
	using namespace ImGui;
	using namespace std;
	using namespace WidgetPanel;
	using Platform::OpenFilesDialog;

	constexpr float kPromptBarHeight = 30.0f;
	constexpr float kHistoryBarHeight = 30.0f;
	constexpr float kComposerHeight = 51.0f;
	constexpr float kChipHeight = 36.0f;
	constexpr float kChipGap = 6.0f;
	constexpr float kActionBtnWidth = 36.0f;
	constexpr float kActionBtnHeight = 30.0f;
	constexpr float kActionBtnRounding = 12.0f;

	// Ограничения контекста для экономии токенов/кэша при отправке истории в ИИ.
	constexpr size_t kMaxContextMessages = 6;   // Последние 3 пары (вопрос + ответ)
	constexpr size_t kMaxSingleMessageChars = 800;
	constexpr size_t kMaxTotalContextChars = 3000;

	struct ChatPreview {
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture;
		int width = 0;
		int height = 0;
	};

	struct AnswerItem {
		string model;
		string latency;
		string message;
		vector<string> imageFiles; // Имена сохранённых картинок в %LOCALAPPDATA%\EchoHint\chats\images
		vector<ChatPreview> previews;
		shared_ptr<const ChatRequest> original;
	};

	struct PromptInfo {
		const char* title;
		const char* filesBadge;
	};

	vector<AnswerItem> gAnswers;
	vector<ChatSession> gAllChats;
	ChatSession gCurrentChat;
	bool gHistoryLoaded = false;

	future<string> gPendingAnswer;
	string gPendingModel;
	int gPendingProvider = -1;
	stop_source gCancellation;
	chrono::steady_clock::time_point gRequestStartedAt{};
	vector<future<string>> gStoppingTasks;
	shared_ptr<const ChatRequest> gOriginalRequest;

	char gPromptBuffer[1024]{};
	bool gScrollToLatest = false;
	bool gFollowingLatest = true;
	int gRetryIndex = -1;

	string TruncateUtf8(const string& text, size_t maxBytes) {
		if (text.size() <= maxBytes)
			return text;

		size_t end = maxBytes;
		while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
			--end;
		}
		return text.substr(0, end) + "...";
	}

	// Собирает только последние несколько текстовых сообщений, чтобы не перегружать кэш и токены модели.
	vector<ChatHistoryTurn> BuildCompactHistoryContext(const vector<AnswerItem>& items) {
		vector<ChatHistoryTurn> reversed;
		size_t totalChars = 0;

		for (auto it = items.rbegin(); it != items.rend() && reversed.size() < kMaxContextMessages; ++it) {
			if (it->latency == "Ошибка" || it->latency == "Остановлен" || it->message.empty())
				continue;
			if (it->message == "Модель отвечает…")
				continue;

			const string clipped = TruncateUtf8(it->message, kMaxSingleMessageChars);
			if (!reversed.empty() && (totalChars + clipped.size() > kMaxTotalContextChars))
				break;

			totalChars += clipped.size();
			reversed.push_back({it->model == "Вы" ? "user" : "assistant", clipped});
		}

		reverse(reversed.begin(), reversed.end());
		return reversed;
	}

	void SyncAndSaveCurrentChat() {
		if (!gHistoryLoaded)
			return;

		// В памяти (gAnswers) храним все сообщения текущей сессии без ограничений;
		// обрезка до последних 50 происходит только при сохранении на диск внутри SaveChat.
		gCurrentChat.messages.clear();
		gCurrentChat.messages.reserve(gAnswers.size());
		for (const AnswerItem& item : gAnswers) {
			if (item.message == "Модель отвечает…")
				continue;
			gCurrentChat.messages.push_back({item.model, item.latency, item.message, item.imageFiles});
		}

		if (!gCurrentChat.messages.empty()) {
			ChatHistory::SaveChat(gCurrentChat, gAllChats);
		}
	}

	void LoadChatIntoView(const ChatSession& session) {
		gCurrentChat = session;
		gAnswers.clear();
		gRetryIndex = -1;

		const filesystem::path imgDir = ChatHistory::GetImagesDirectory();
		for (const StoredMessage& stored : session.messages) {
			AnswerItem item;
			item.model = stored.model;
			item.latency = stored.latency;
			item.message = stored.text;
			item.imageFiles = stored.imageFiles;

			for (const string& filename : stored.imageFiles) {
				if (imgDir.empty() || filename.empty())
					continue;

				const filesystem::path imgPath = imgDir / filesystem::u8path(filename);
				int w = 0, h = 0;
				if (ID3D11ShaderResourceView* tex = LoadFilePreview(imgPath, w, h)) {
					ChatPreview preview;
					preview.texture.Attach(tex);
					preview.width = w;
					preview.height = h;
					item.previews.push_back(move(preview));
				}
			}

			gAnswers.push_back(move(item));
		}

		gScrollToLatest = true;
		gFollowingLatest = true;
	}

	void EnsureHistoryLoaded() {
		if (gHistoryLoaded)
			return;

		gHistoryLoaded = true;
		gAllChats = ChatHistory::LoadAllChats();
		if (!gAllChats.empty()) {
			LoadChatIntoView(gAllChats.front());
			LogInfo("AnswerUI", "Открыт последний чат: " + gCurrentChat.title);
		} else {
			gCurrentChat = ChatHistory::CreateNewChat();
			LogInfo("AnswerUI", "Создан новый пустой чат");
		}
	}

	void StartNewChat() {
		if (gPendingAnswer.valid())
			return;

		SyncAndSaveCurrentChat();
		gCurrentChat = ChatHistory::CreateNewChat();
		gAnswers.clear();
		gRetryIndex = -1;
		gScrollToLatest = true;
		LogInfo("AnswerUI", "Создан новый чат");
	}

	void SwitchToChat(const ChatSession& target) {
		if (gPendingAnswer.valid() || target.id == gCurrentChat.id)
			return;

		SyncAndSaveCurrentChat();
		LoadChatIntoView(target);
		ChatHistory::SaveChat(gCurrentChat, gAllChats);
		LogInfo("AnswerUI", "Переключение на чат: " + gCurrentChat.title);
	}

	void FinishRequest(AnswerItem answer) {
		if (gRetryIndex >= 0) {
			gAnswers[gRetryIndex] = move(answer);
			gRetryIndex = -1;
		} else {
			gAnswers.push_back(move(answer));
		}
		SyncAndSaveCurrentChat();
	}

	void StopRequest() {
		if (!gPendingAnswer.valid())
			return;

		gCancellation.request_stop();
		gStoppingTasks.push_back(move(gPendingAnswer));

		FinishRequest({gPendingModel, "Остановлен", "Запрос остановлен.", {}, {}, gOriginalRequest});
		LogInfo("AnswerUI", "Запрос остановлен (" + gPendingModel + ")");
	}

	void StartRequest(ChatRequest request, UiState& state, int retryIndex = -1) {
		request.token.clear();
		gOriginalRequest = make_shared<ChatRequest>(request);
		gPendingProvider = state.modelIndex;

		request.local = (state.modelIndex == 0);
		request.gemini = (string(GetAiProvider(state.modelIndex)) == "gemini");
		request.model = request.local ? state.localModel : GetAiModel(state.modelIndex).id;
		if (!request.local)
			request.token = state.apiTokens[GetAiProvider(state.modelIndex)];

		gPendingModel = request.model;
		gCancellation = stop_source{};
		gRequestStartedAt = chrono::steady_clock::now();
		gPendingAnswer = async(launch::async, RequestChatAnswer, move(request), gCancellation.get_token());
		gRetryIndex = retryIndex;

		if (retryIndex >= 0) {
			gAnswers[retryIndex] = {gPendingModel, "", "Модель отвечает…", {}, {}, {}};
			LogInfo("AnswerUI", "Повтор запроса к модели: " + gPendingModel);
		} else {
			LogInfo("AnswerUI", "Отправка запроса к модели: " + gPendingModel);
		}
	}

	void SaveReplyToFile(const string& message) {
		const filesystem::path target = Platform::SaveMarkdownDialog(L"Ответ.md");
		if (target.empty())
			return;

		ofstream file(target, ios::binary);
		file << message;
		file.close();

		if (file) {
			LogInfo("AnswerUI", "Ответ сохранён в файл");
		} else {
			LogError("AnswerUI", "Не удалось сохранить ответ в файл");
			HWND owner = static_cast<HWND>(GetMainViewport()->PlatformHandleRaw);
			MessageBoxW(owner, L"Не удалось сохранить ответ.", L"EchoHint", MB_ICONERROR);
		}
	}

	void CollectCompletedAnswer() {
		if (!gPendingAnswer.valid() || gPendingAnswer.wait_for(chrono::seconds(0)) != future_status::ready)
			return;

		const bool followReply = gRetryIndex < 0 && gFollowingLatest;
		const auto ms = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - gRequestStartedAt).count();
		char latencyBuf[32]{};
		if (ms < 1000) {
			snprintf(latencyBuf, sizeof(latencyBuf), "%lld мс", ms);
		} else {
			snprintf(latencyBuf, sizeof(latencyBuf), "%.1f с", static_cast<double>(ms) / 1000.0);
		}
		try {
			string reply = gPendingAnswer.get();
			FinishRequest({gPendingModel, latencyBuf, NormalizeMarkdownReply(move(reply)), {}, {}, gOriginalRequest});
			LogInfo("AnswerUI", "Ответ получен от " + gPendingModel + " за " + string(latencyBuf));
		} catch (const exception& error) {
			FinishRequest({gPendingModel, "Ошибка", error.what(), {}, {}, gOriginalRequest});
			LogError("AnswerUI", "Ошибка ответа (" + gPendingModel + "): " + error.what());
		} catch (...) {
			FinishRequest({gPendingModel, "Ошибка", "Не удалось обработать ответ сервера.", {}, {}, gOriginalRequest});
			LogError("AnswerUI", "Неизвестная ошибка при обработке ответа от " + gPendingModel);
		}
		gScrollToLatest = followReply;
	}

	void DrawPaperclipIcon(ImDrawList* draw, ImVec2 origin, ImU32 color) {
		auto pt = [origin](float x, float y) { return ImVec2(origin.x + x, origin.y + y); };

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

	float DrawPromptBar(const PromptInfo& info) {
		const ImVec2 pos = GetCursorScreenPos();
		const float right = GetWindowPos().x + GetWindowWidth();
		ImDrawList* draw = GetWindowDrawList();

		draw->AddRectFilled(pos, {right, pos.y + kPromptBarHeight}, IM_COL32(255, 255, 255, 5));
		draw->AddLine({pos.x, pos.y + kPromptBarHeight - 1.0f}, {right, pos.y + kPromptBarHeight - 1.0f},
		              IM_COL32(255, 255, 255, 13));

		const float badgeTextW = Width(info.filesBadge, monoFont, 14.0f);
		const float badgeWidth = badgeTextW + 12.0f;
		const float badgeX = right - 14.0f - badgeWidth;
		Badge({badgeX, pos.y + 4.0f}, info.filesBadge);

		draw->PushClipRect(pos, {badgeX - 8.0f, pos.y + kPromptBarHeight}, true);
		Label({pos.x + 14.0f, pos.y}, kPromptBarHeight, "Промпт:", regularFont, 16.0f, muted);

		const float labelLeft = pos.x + 20.0f + Width("Промпт:", regularFont, 16.0f);
		Label({labelLeft, pos.y}, kPromptBarHeight,
		      FitLabel(info.title, regularFont, 16.0f, badgeX - labelLeft - 8.0f).c_str(), regularFont, 16.0f, text);

		draw->PopClipRect();
		Dummy({1.0f, kPromptBarHeight});
		return badgeWidth;
	}

	void DrawPlusIcon(ImDrawList* draw, float cx, float cy, ImU32 color) {
		// Строго симметричный крестик 9x9 вокруг центрального пикселя (cx, cy).
		const float x = IM_ROUND(cx);
		const float y = IM_ROUND(cy);
		draw->AddRectFilled({x - 4.0f, y}, {x + 5.0f, y + 1.0f}, color);
		draw->AddRectFilled({x, y - 4.0f}, {x + 1.0f, y + 5.0f}, color);
	}

	void DrawHistoryBar(float targetBtnWidth) {
		const ImVec2 pos = GetCursorScreenPos();
		const float windowWidth = GetWindowWidth();
		const float right = GetWindowPos().x + windowWidth;
		ImDrawList* draw = GetWindowDrawList();

		draw->AddRectFilled(pos, {right, pos.y + kHistoryBarHeight}, IM_COL32(255, 255, 255, 5));
		draw->AddLine({pos.x, pos.y + kHistoryBarHeight - 1.0f}, {right, pos.y + kHistoryBarHeight - 1.0f},
		              IM_COL32(255, 255, 255, 13));

		const bool busy = gPendingAnswer.valid();
		constexpr float kBtnH = 20.0f;
		constexpr float kPadY = 4.0f;
		const float btnY = pos.y + kPadY;

		const char* newText = "Новый";
		constexpr float kNewFontSize = 16.0f;
		constexpr float kPlusWidth = 9.0f;
		constexpr float kPlusGap = 5.0f;
		const float newTextW = Width(newText, regularFont, kNewFontSize);
		const float minBtnWidth = IM_ROUND(kPlusWidth + kPlusGap + newTextW + 14.0f);
		const float newBtnWidth = max(IM_ROUND(targetBtnWidth), minBtnWidth);
		const float newBtnX = IM_ROUND(right - 14.0f - newBtnWidth);

		// Кнопка выбора чата: текст "Чат:" начинается ровно на pos.x + 14.0f (как "Промпт:" строкой выше).
		constexpr float kBarFontSize = 16.0f;
		const float selectorX = pos.x + 8.0f;
		const float selectorWidth = max(40.0f, newBtnX - selectorX - 8.0f);
		SetCursorScreenPos({selectorX, btnY});
		if (InvisibleButton("##chat_history_btn", {selectorWidth, kBtnH})) {
			OpenPopup("##chat_history_popup");
		}
		RegisterInputItem();

		const bool selectorHovered = IsItemHovered();
		if (selectorHovered) {
			draw->AddRectFilled(GetItemRectMin(), GetItemRectMax(), IM_COL32(255, 255, 255, 16), 4.0f);
			SetMouseCursor(ImGuiMouseCursor_Hand);
		}
		const ImVec2 popupAnchor = {pos.x + 12.0f, pos.y + kHistoryBarHeight + 4.0f};
		const float arrowRight = selectorX + selectorWidth;

		draw->PushClipRect({selectorX, pos.y}, {arrowRight, pos.y + kHistoryBarHeight}, true);
		Label({pos.x + 14.0f, pos.y}, kHistoryBarHeight, "Чат:", regularFont, kBarFontSize, muted);
		const float titleLeft = pos.x + 20.0f + Width("Чат:", regularFont, kBarFontSize);
		const string titleFit = FitLabel(gCurrentChat.title.c_str(), regularFont, kBarFontSize,
		                                 arrowRight - titleLeft - 20.0f);
		Label({titleLeft, pos.y}, kHistoryBarHeight, titleFit.c_str(), regularFont, kBarFontSize, text);
		DrawArrow({arrowRight - 10.0f, pos.y + kHistoryBarHeight * 0.5f}, muted, IsPopupOpen("##chat_history_popup"));
		draw->PopClipRect();

		// Кнопка "+ Новый" в стиле Badge (скругление 4px, фон IM_COL32(255, 255, 255, 15))
		SetCursorScreenPos({newBtnX, btnY});
		BeginDisabled(busy);
		const bool newClicked = InvisibleButton("##new_chat_btn", {newBtnWidth, kBtnH});
		RegisterInputItem();
		const bool newHovered = !busy && IsItemHovered();
		EndDisabled();

		const ImU32 newBtnBg = newHovered ? IM_COL32(255, 255, 255, 30) : IM_COL32(255, 255, 255, 15);
		const ImU32 newBtnColor = busy ? muted : (newHovered ? light : IM_COL32(203, 213, 225, 255));
		draw->AddRectFilled(GetItemRectMin(), GetItemRectMax(), newBtnBg, 4.0f);
		const float contentW = kPlusWidth + kPlusGap + newTextW;
		const float contentStartX = IM_ROUND(newBtnX + (newBtnWidth - contentW) * 0.5f);
		DrawPlusIcon(draw, contentStartX + 4.0f, btnY + kBtnH * 0.5f, newBtnColor);
		Label({contentStartX + kPlusWidth + kPlusGap, btnY}, kBtnH, newText, regularFont, kNewFontSize, newBtnColor);

		if (newHovered)
			SetMouseCursor(ImGuiMouseCursor_Hand);

		if (newClicked)
			StartNewChat();

		// Всплывающее меню истории чатов (до 10 сохранённых чатов)
		SetNextWindowPos(popupAnchor);
		SetNextWindowSize({min(344.0f, windowWidth - 20.0f), 0.0f}, ImGuiCond_Always);

		PushStyleVar(ImGuiStyleVar_PopupRounding, 14.0f);
		PushStyleVar(ImGuiStyleVar_WindowPadding, {12.0f, 12.0f});
		PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.0f, 8.0f});
		PushStyleColor(ImGuiCol_PopupBg, IM_COL32(18, 20, 28, 252));
		PushStyleColor(ImGuiCol_Border, IM_COL32(40, 44, 54, 255));

		if (BeginPopup("##chat_history_popup", ImGuiWindowFlags_NoMove)) {
			RegisterInputWindow();
			PushFont(boldFont, 17.0f);
			const string headerText = "История (" + to_string(gAllChats.size()) + "/10)";
			TextColored(ColorConvertU32ToFloat4(light), "%s", headerText.c_str());
			PopFont();
			Separator();

			if (gAllChats.empty()) {
				PushFont(regularFont, 16.5f);
				TextColored(ColorConvertU32ToFloat4(muted), "Сохранённых чатов пока нет");
				PopFont();
			} else {
				string deleteId;
				constexpr float kRowH = 44.0f;
				constexpr float kRowGap = 8.0f;
				const float exactH = static_cast<float>(gAllChats.size()) * kRowH +
				                     static_cast<float>(gAllChats.size() - 1) * kRowGap;
				const float listH = min(280.0f, exactH);

				if (BeginChild("##chats_scroll", {0.0f, listH})) {
					for (size_t i = 0; i < gAllChats.size(); ++i) {
						const ChatSession& chat = gAllChats[i];
						const bool isCurrent = (chat.id == gCurrentChat.id);
						PushID(static_cast<int>(i));

						const float rowW = GetContentRegionAvail().x;
						const float delW = 28.0f;
						const ImVec2 rowPos = GetCursorScreenPos();

						BeginDisabled(busy);
						const bool rowClicked = InvisibleButton("##open_chat", {rowW - delW - 4.0f, kRowH});
						RegisterInputItem();
						const bool rowHover = !busy && IsItemHovered();
						EndDisabled();

						ImDrawList* pDraw = GetWindowDrawList();
						const ImU32 rowBg = isCurrent
							? IM_COL32(39, 42, 49, 255)
							: (rowHover ? IM_COL32(255, 255, 255, 20) : IM_COL32(255, 255, 255, 8));
						pDraw->AddRectFilled(rowPos, {rowPos.x + rowW, rowPos.y + kRowH}, rowBg, 9.0f);
						if (isCurrent) {
							pDraw->AddRect(rowPos, {rowPos.x + rowW, rowPos.y + kRowH}, IM_COL32(72, 76, 85, 255), 9.0f);
						}

						const string dateStr = ChatHistory::FormatLastOpened(chat.lastOpenedEpoch);
						constexpr float kItemFontSize = 17.0f;
						constexpr float kDateFontSize = 15.5f;
						const float dateW = Width(dateStr.c_str(), monoFont, kDateFontSize);
						const float titleMaxW = rowW - delW - dateW - 28.0f;

						const float rowCenterY = VisibleTextBounds("Абв", regularFont, kItemFontSize).GetCenter().y;
						const float rowTextY = rowPos.y + IM_ROUND(kRowH * 0.5f - rowCenterY);
						pDraw->AddText(regularFont, kItemFontSize, {rowPos.x + 12.0f, rowTextY},
						               isCurrent ? light : text,
						               FitLabel(chat.title.c_str(), regularFont, kItemFontSize, titleMaxW).c_str());

						const float dateCenterY = VisibleTextBounds("00:00", monoFont, kDateFontSize).GetCenter().y;
						const float dateTextY = rowPos.y + IM_ROUND(kRowH * 0.5f - dateCenterY);
						pDraw->AddText(monoFont, kDateFontSize, {rowPos.x + rowW - delW - dateW - 10.0f, dateTextY},
						               muted, dateStr.c_str());

						SetCursorScreenPos({rowPos.x + rowW - delW - 2.0f, rowPos.y + (kRowH - 26.0f) * 0.5f});
						BeginDisabled(busy);
						const bool delClicked = InvisibleButton("##del_chat", {delW, 26.0f});
						RegisterInputItem();
						const bool delHover = !busy && IsItemHovered();
						EndDisabled();

						Label(GetItemRectMin(), 26.0f, "×", regularFont, 19.0f,
						      delHover ? IM_COL32(248, 113, 113, 255) : muted, delW);
						if (rowHover || delHover)
							SetMouseCursor(ImGuiMouseCursor_Hand);

						// Ставим курсор ровно на низ карточки; ItemSpacing.y (8px) сам добавит ровно 8px до следующей.
						SetCursorScreenPos({rowPos.x, rowPos.y + kRowH});
						Dummy({0.0f, 0.0f});

						if (rowClicked) {
							SwitchToChat(chat);
							CloseCurrentPopup();
							PopID();
							break;
						}
						if (delClicked) {
							deleteId = chat.id;
						}

						PopID();
					}
				}
				EndChild();

				if (!deleteId.empty()) {
					const bool deletingCurrent = (deleteId == gCurrentChat.id);
					ChatHistory::DeleteChat(deleteId, gAllChats);
					if (deletingCurrent) {
						if (!gAllChats.empty()) {
							LoadChatIntoView(gAllChats.front());
						} else {
							gCurrentChat = ChatHistory::CreateNewChat();
							gAnswers.clear();
						}
					}
				}
			}

			EndPopup();
		}

		PopStyleColor(2);
		PopStyleVar(3);

		SetCursorScreenPos(pos);
		Dummy({1.0f, kHistoryBarHeight});
	}

	bool DrawCardActionButton(const char* id, const char* tooltip, bool isRetry, ImVec2 pos, bool disabled = false) {
		constexpr float kBtnSize = 26.0f;
		SetCursorScreenPos(pos);
		BeginDisabled(disabled);

		const bool clicked = InvisibleButton(id, {kBtnSize, kBtnSize});
		RegisterInputItem();

		const bool hovered = !disabled && IsItemHovered();
		EndDisabled();

		ImDrawList* draw = GetWindowDrawList();
		const ImU32 bg = disabled
			? IM_COL32(255, 255, 255, 8)
			: (hovered ? IM_COL32(255, 255, 255, 36) : IM_COL32(255, 255, 255, 16));
		const ImU32 border = hovered ? IM_COL32(255, 255, 255, 55) : IM_COL32(255, 255, 255, 26);
		const ImU32 iconColor = disabled ? muted : (hovered ? light : text);

		draw->AddRectFilled(GetItemRectMin(), GetItemRectMax(), bg, 7.0f);
		draw->AddRect(GetItemRectMin(), GetItemRectMax(), border, 7.0f);

		const char* icon = isRetry ? "\uE72C" : "\uE896";
		Label(GetItemRectMin(), kBtnSize, icon, actionIconFont, 13.0f, iconColor, kBtnSize);

		if (hovered) {
			SetMouseCursor(ImGuiMouseCursor_Hand);
			SetTooltip("%s", tooltip);
		}
		return clicked;
	}

	void DrawAnswerCard(const AnswerItem& item, int index, UiState& state) {
		PushID(index);

		const ImVec2 pos = GetCursorScreenPos();
		const float width = GetContentRegionAvail().x;
		constexpr float kPadX = 14.0f;
		const float innerWidth = ImMax(1.0f, width - kPadX * 2.0f);
		const ImVec2 textStart(pos.x + kPadX, pos.y + 38.0f);

		ImDrawList* draw = GetWindowDrawList();
		ImDrawListSplitter layers;
		layers.Split(draw, 2);

		layers.SetCurrentChannel(draw, 1);
		const float latencyW = Width(item.latency.c_str(), monoFont, 14.0f);
		Label({pos.x + kPadX, pos.y + 4.0f}, 24.0f,
		      FitLabel(item.model.c_str(), monoFont, 14.0f, innerWidth - latencyW - 6.0f).c_str(),
		      monoFont, 14.0f, muted);
		Label({pos.x + width - kPadX - latencyW, pos.y + 4.0f}, 24.0f, item.latency.c_str(), monoFont, 14.0f, muted);

		draw->AddLine({pos.x + kPadX, pos.y + 30.0f}, {pos.x + width - kPadX, pos.y + 30.0f},
		              IM_COL32(255, 255, 255, 18));

		SetCursorScreenPos(textStart);
		float bottom = DrawMarkdownContent(item.message, textStart, innerWidth, item.model != "Вы");

		for (const auto& preview : item.previews) {
			const float scale = ImMin(1.0f, ImMin(innerWidth / preview.width, 120.0f / preview.height));

			SetCursorScreenPos({textStart.x, bottom + 6.0f});
			Image(preview.texture.Get(), {preview.width * scale, preview.height * scale});
			bottom = GetItemRectMax().y;
		}

		if (item.original) {
			const float actionsY = bottom + 10.0f;
			if (DrawCardActionButton("##retry_btn", "Повторить запрос", true, {textStart.x, actionsY},
			                         gPendingAnswer.valid()))
				StartRequest(*item.original, state, index);

			if (DrawCardActionButton("##save_btn", "Сохранить в Markdown", false, {textStart.x + 32.0f, actionsY}))
				SaveReplyToFile(item.message);

			bottom = actionsY + 26.0f;
		}

		bottom += 12.0f;

		layers.SetCurrentChannel(draw, 0);
		draw->AddRectFilled(pos, {pos.x + width, bottom}, IM_COL32(255, 255, 255, 12), kActionBtnRounding);
		draw->AddRect(pos, {pos.x + width, bottom}, IM_COL32(255, 255, 255, 34), kActionBtnRounding);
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

		const auto flags = draw->Flags;
		draw->Flags |= ImDrawListFlags_AntiAliasedLines;

		const ImVec2 center = GetCurrentContext()->LastItemData.Rect.GetCenter();
		DrawPaperclipIcon(draw, {center.x - 6.5f, center.y - 7.5f}, text);
		draw->Flags = flags;

		if (hovered)
			SetMouseCursor(ImGuiMouseCursor_Hand);

		return clicked;
	}

	bool DrawPromptInput(ImVec2 pos, float width, char* buffer, size_t bufferSize) {
		SetCursorScreenPos(pos);

		const char* hint = "Запрос или перетащите файлы...";
		const float baselineCenter = VisibleTextBounds(hint, GetFont(), GetFontSize()).GetCenter().y;
		const float paddingY = IM_ROUND(kActionBtnHeight * 0.5f - baselineCenter);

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
		ImDrawList* draw = GetWindowDrawList();
		draw->AddRectFilled(GetItemRectMin(), GetItemRectMax(),
		                    IM_COL32(255, 255, 255, hovered ? 38 : 26), kActionBtnRounding);

		const auto flags = draw->Flags;
		draw->Flags |= ImDrawListFlags_AntiAliasedLines;
		const ImVec2 mid(pos.x + kActionBtnWidth * 0.5f, pos.y + kActionBtnHeight * 0.5f);

		if (gPendingAnswer.valid()) {
			draw->AddRectFilled({mid.x - 4.0f, mid.y - 4.0f}, {mid.x + 4.0f, mid.y + 4.0f}, light, 1.0f);
			draw->Flags = flags;
			if (hovered)
				SetTooltip("Остановить запрос");

			return clicked;
		}

		draw->AddLine({mid.x - 6.0f, mid.y}, {mid.x + 6.0f, mid.y}, light, 1.5f);
		draw->PathLineTo({mid.x + 2.0f, mid.y - 4.0f});
		draw->PathLineTo({mid.x + 6.0f, mid.y});
		draw->PathLineTo({mid.x + 2.0f, mid.y + 4.0f});
		draw->PathStroke(light, 0, 1.5f);
		draw->Flags = flags;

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
			const float chipWidth = ImMin(availableWidth,
			                              GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, img.name.c_str()).x + leftPad + 24.0f);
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
			const float chipWidth = ImMin(availableWidth,
			                              GetFont()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, img.name.c_str()).x + leftPad + 24.0f);
			if (x > pos.x + 10.0f && x + chipWidth > maxX) {
				x = pos.x + 10.0f;
				y += kChipHeight + kChipGap;
			}

			const ImVec2 chipPos = {x, y};
			draw->AddRectFilled(chipPos, {chipPos.x + chipWidth, chipPos.y + kChipHeight},
			                    IM_COL32(16, 185, 129, 28), 8.0f);
			draw->AddRect(chipPos, {chipPos.x + chipWidth, chipPos.y + kChipHeight},
			              IM_COL32(16, 185, 129, 75), 8.0f);

			if (img.texture)
				draw->AddImageRounded(
					img.texture,
					{chipPos.x + 4.0f, chipPos.y + 4.0f},
					{chipPos.x + 32.0f, chipPos.y + 32.0f},
					{0.0f, 0.0f}, {1.0f, 1.0f}, IM_COL32_WHITE, 5.0f
				);

			draw->AddText(GetFont(), 14.0f, {chipPos.x + leftPad, chipPos.y + 11.0f}, IM_COL32(167, 243, 208, 255),
			              FitLabel(img.name.c_str(), GetFont(), 14.0f, chipWidth - leftPad - 24.0f).c_str());

			SetCursorScreenPos(chipPos);
			InvisibleButton("##preview_img", {chipWidth - 20.0f, kChipHeight});
			RegisterInputItem();

			if (IsItemHovered() && img.texture) {
				const float scale = min(1.0f, 280.0f / static_cast<float>(img.width));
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
				LogInfo("AnswerUI", "Удалено вложение: " + img.name);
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
		const float footerTop = pos.y + attachmentsHeight;
		const float footerBottom = GetWindowPos().y + GetWindowHeight();
		const float rowY = IM_ROUND((footerTop + footerBottom - kActionBtnHeight) * 0.5f);
		const float inputLeft = pos.x + 52.0f;
		const float sendX = right - 46.0f;
		const float inputWidth = sendX - 6.0f - inputLeft;

		if (DrawAttachButton({pos.x + 10.0f, rowY})) {
			const auto selectedFiles = OpenFilesDialog(L"Прикрепить файлы к сообщению");
			if (!selectedFiles.empty())
				LogInfo("AnswerUI", "Прикреплено файлов: " + to_string(selectedFiles.size()));

			for (const auto& path : selectedFiles) {
				AttachedImage attachment;
				const auto name = path.filename().u8string();
				attachment.name.assign(name.begin(), name.end());
				attachment.path = path;
				attachment.texture = LoadFilePreview(path, attachment.width, attachment.height);
				state.pendingImages.push_back(move(attachment));
			}
		}

		const bool enterPressed = DrawPromptInput({inputLeft, rowY}, inputWidth, gPromptBuffer, sizeof(gPromptBuffer));
		const bool wasPending = gPendingAnswer.valid();
		const bool sendClicked = DrawSendButton({sendX, rowY});

		if (wasPending && sendClicked)
			StopRequest();

		if (!wasPending && (enterPressed || sendClicked) && (gPromptBuffer[0] || !state.pendingImages.empty())) {
			const auto& prompt = state.prompts.items[state.prompts.selected];
			ChatRequest request;
			request.question = gPromptBuffer;
			request.instruction = prompt.instruction;
			request.files = prompt.files;
			request.history = BuildCompactHistoryContext(gAnswers);

			AnswerItem outgoing{"Вы", "", request.question};
			string& message = outgoing.message;

			for (const auto& image : state.pendingImages) {
				if (image.removeAfterRender)
					continue;

				string storedImgName;
				if (image.path.empty()) {
					request.images.push_back(image.pngBytes);
					storedImgName = ChatHistory::SaveImageBytes(image.pngBytes);
				} else {
					request.files.push_back(image.path);
					storedImgName = ChatHistory::CopyImageFile(image.path);
				}

				if (!storedImgName.empty())
					outgoing.imageFiles.push_back(move(storedImgName));
				if (image.texture)
					outgoing.previews.push_back({image.texture, image.width, image.height});
				if (!message.empty())
					message += "\n";

				message += image.name;
			}

			if (message.empty())
				return;

			StartRequest(move(request), state);
			gAnswers.push_back(move(outgoing));
			SyncAndSaveCurrentChat();

			gScrollToLatest = true;
			gPromptBuffer[0] = '\0';

			for (auto& image : state.pendingImages) {
				image.removeAfterRender = true;
			}
		}
	}
}

bool IsChatRequestPending() {
	return gPendingAnswer.valid();
}

void AskAboutTranscript(const std::string& text, UiState& state) {
	if (text.empty() || IsChatRequestPending())
		return;

	EnsureHistoryLoaded();
	const auto& prompt = state.prompts.items[state.prompts.selected];
	ChatRequest request;
	request.question = text;
	request.instruction = prompt.instruction;
	request.files = prompt.files;
	request.history = BuildCompactHistoryContext(gAnswers);

	StartRequest(std::move(request), state);
	gAnswers.push_back({"Вы", "", text});
	SyncAndSaveCurrentChat();
	gScrollToLatest = true;
	if (!state.showAnswers) {
		state.showAnswers = true;
		MarkSettingsChanged();
	}
}

void UpdateChatRequests(UiState& state) {
	EnsureHistoryLoaded();

	if (gPendingAnswer.valid() &&
	    (gPendingProvider != state.modelIndex || (gPendingProvider == 0 && gPendingModel != state.localModel))) {
		LogWarning("AnswerUI", "Запрос прерван из-за смены модели");
		StopRequest();
	}

	erase_if(gStoppingTasks, [](auto& job) {
		return job.wait_for(chrono::seconds(0)) == future_status::ready;
	});
	CollectCompletedAnswer();
}

void ShutdownChat() {
	gCancellation.request_stop();
	if (gPendingAnswer.valid()) {
		LogInfo("AnswerUI", "Ожидание завершения активного запроса при выходе");
		gPendingAnswer.wait();
	}

	SyncAndSaveCurrentChat();
	gStoppingTasks.clear();
}

void DrawAnswersPanel(UiState& state) {
	EnsureHistoryLoaded();

	const RECT area = GetPrimaryMonitorArea();
	const ImVec2 anchor = {area.right - 24.0f, area.top + 84.0f};
	const ImVec2 pivot = {1.0f, 0.0f};
	const ImVec2 size = {380.0f, 420.0f};

	if (BeginWidgetPanel("Ответы ИИ", anchor, pivot, size, state.showMain)) {
		const bool wasOpen = state.showAnswers;
		Header("Ответы нейросети", GetAiModel(state.modelIndex).badge, state.showAnswers, false);
		if (wasOpen != state.showAnswers) {
			LogInfo("AnswerUI", state.showAnswers ? "Панель ответов открыта" : "Панель ответов скрыта");
			MarkSettingsChanged();
		}

		const auto& prompt = state.prompts.items[state.prompts.selected];
		const size_t count = prompt.files.size();
		const bool teens = (count % 100 >= 11 && count % 100 <= 14);
		const char* suffix = (!teens && count % 10 == 1)
			? " файл"
			: (!teens && count % 10 >= 2 && count % 10 <= 4)
			? " файла"
			: " файлов";

		const string filesBadge = to_string(count) + suffix;
		const float badgeWidth = DrawPromptBar({prompt.title.c_str(), filesBadge.c_str()});
		DrawHistoryBar(badgeWidth);

		const float attachmentsHeight = CalcAttachmentsHeight(state, GetWindowWidth() - 20.0f);
		if (BeginBody("##answers", -(kComposerHeight + attachmentsHeight))) {
			for (size_t i = 0; i < gAnswers.size(); ++i) {
				if (i > 0)
					Dummy({0.0f, 8.0f});

				DrawAnswerCard(gAnswers[i], static_cast<int>(i), state);
			}

			if (gPendingAnswer.valid() && gRetryIndex < 0) {
				const float width = GetContentRegionAvail().x;
				Label(GetCursorScreenPos(), 24.0f, "Модель отвечает…", regularFont, 16.0f, muted, width);
				Dummy({width, 24.0f});
			}

			gFollowingLatest = (GetScrollY() >= GetScrollMaxY() - 2.0f);
			if (gScrollToLatest && GetIO().MouseWheel == 0.0f) {
				SetScrollHereY(1.0f);
				gFollowingLatest = true;
			}

			gScrollToLatest = false;
		}

		EndChild();
		DrawComposer(state);
	}

	EndWidgetPanel();
}
