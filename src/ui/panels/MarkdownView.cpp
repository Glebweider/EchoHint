#include "ui/panels/MarkdownView.h"
#include "ui/Widgets.h"
#include "ui/panels/WidgetPanel.h"

#include <cctype>
#include <cfloat>
#include <string_view>


namespace {
	using namespace ImGui;
	using std::string, std::string_view;
	using WidgetPanel::monoFont, WidgetPanel::boldFont, WidgetPanel::regularFont;

	void DrawCodeBlock(const string& source, float width) {
		string code;
		size_t column = 0;

		for (unsigned char ch : source) {
			if (ch == '\t') {
				const size_t spaces = 4 - (column % 4);
				code.append(spaces, ' ');
				column += spaces;
			} else if (ch != '\r') {
				code += static_cast<char>(ch);
				if (ch == '\n') {
					column = 0;
				} else if ((ch & 0xC0) != 0x80) {
					++column;
				}
			}
		}

		PushFont(monoFont, 16.0f);
		const ImVec2 extent = CalcTextSize(code.c_str(), nullptr, false);
		const float lineHeight = GetTextLineHeight();
		const float height = ImMax(lineHeight, extent.y) + lineHeight;

		PushStyleColor(ImGuiCol_ChildBg, IM_COL32(14, 17, 23, 255));
		const float scrollbar = (extent.x + 18.0f > width) ? GetStyle().ScrollbarSize : 0.0f;

		if (BeginChild("##code", {width, height + 12.0f + scrollbar}, 0, ImGuiWindowFlags_HorizontalScrollbar)) {
			const ImVec2 origin(GetCursorScreenPos().x + 8.0f, GetCursorScreenPos().y + 6.0f);
			SetCursorScreenPos(origin);

			// Прозрачный InputTextMultiline поверх цветного текста нужен, чтобы пользователь мог выделять и копировать код.
			PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 0.0f});
			PushStyleColor(ImGuiCol_FrameBg, 0u);
			PushStyleColor(ImGuiCol_Text, 0u);

			InputTextMultiline("##select", code.data(), code.size() + 1,
								{ImMax(width - 16.0f, extent.x + 2.0f), height},
								ImGuiInputTextFlags_ReadOnly);
			RegisterInputItem();
			PopStyleColor(2);
			PopStyleVar();

			ImVec2 pen = origin;
			constexpr string_view kKeywords =
				" alignas auto bool break case catch char class const constexpr continue default delete do double "
				"else enum explicit false float for if int long namespace new nullptr override private protected "
				"public return short signed sizeof static static_cast struct switch template this throw true try "
				"typename union unsigned using virtual void while ";

			for (size_t i = 0; i < code.size();) {
				const size_t begin = i++;
				const unsigned char ch = static_cast<unsigned char>(code[begin]);
				ImU32 color = IM_COL32(211, 218, 228, 255);

				if (ch == '\n') {
					pen.x = origin.x;
					pen.y += lineHeight;
					continue;
				}

				if (ch == '#' || (ch == '/' && i < code.size() && code[i] == '/')) {
					i = code.find('\n', i);
					if (i == string::npos)
						i = code.size();

					color = (ch == '#') ? IM_COL32(193, 145, 216, 255) : IM_COL32(123, 159, 110, 255);
				} else if (ch == '"' || ch == '\'') {
					while (i < code.size() && code[i] != '\n') {
						if (static_cast<unsigned char>(code[i++]) == ch)
							break;

						if (code[i - 1] == '\\' && i < code.size() && code[i] != '\n')
							++i;
					}
					color = IM_COL32(220, 166, 132, 255);
				} else if (isalnum(ch) || ch == '_' || ch >= 128) {
					while (i < code.size() && (isalnum(static_cast<unsigned char>(code[i])) || code[i] == '_' ||
						static_cast<unsigned char>(code[i]) >= 128)) {
						++i;
					}

					if (isdigit(ch)) {
						color = IM_COL32(177, 199, 157, 255);
					} else if (kKeywords.find(" " + code.substr(begin, i - begin) + " ") != string_view::npos) {
						color = IM_COL32(107, 172, 225, 255);
					} else if (i < code.size() && code[i] == '(') {
						color = IM_COL32(226, 212, 157, 255);
					}
				}

				const char* token = code.data() + begin;
				GetWindowDrawList()->AddText(pen, color, token, code.data() + i);
				pen.x += GetFont()->CalcTextSizeA(GetFontSize(), FLT_MAX, 0.0f, token, code.data() + i).x;
			}
		}

		EndChild();
		PopStyleColor();
		PopFont();
	}
}

string NormalizeMarkdownReply(string reply) {
	if (reply.find("\\*\\*") == string::npos && reply.find("\\`\\`\\`") == string::npos)
		return reply;

	string result;
	result.reserve(reply.size());
	constexpr string_view kPunctuation = "*`#<>_";

	for (size_t i = 0; i < reply.size(); ++i) {
		if (reply.compare(i, 6, "&#x20;") == 0) {
			result += ' ';
			i += 5;
			continue;
		}

		if (reply[i] == '\\' && i + 1 < reply.size()) {
			if (reply[i + 1] == '\n' || reply[i + 1] == '\r')
				continue;
			if (kPunctuation.find(reply[i + 1]) != string_view::npos)
				++i;
		}

		result += reply[i];
	}
	return result;
}

float DrawMarkdownContent(const string& text, ImVec2 startPos, float width, bool enableFormatting) {
	float bottom = startPos.y;
	size_t start = 0;

	while (start < text.size()) {
		const size_t end = text.find('\n', start);
		string line = text.substr(start, end - start);

		if (enableFormatting && line.starts_with("```")) {
			const size_t first = (end == string::npos) ? text.size() : end + 1;
			size_t close = first;

			while (close < text.size() && text.compare(close, 3, "```") != 0) {
				close = text.find('\n', close);
				if (close == string::npos) {
					close = text.size();
					break;
				}

				++close;
			}

			PushID(static_cast<int>(start));
			SetCursorScreenPos({startPos.x, bottom});
			DrawCodeBlock(text.substr(first, close - first), width);
			bottom = GetItemRectMax().y + 4.0f;
			PopID();

			start = text.find('\n', close);
			if (start == string::npos)
				break;

			++start;
			continue;
		}

		bool isHeading = false;
		if (enableFormatting) {
			const size_t prefix = line.find_first_not_of('#');
			isHeading = (prefix > 0 && prefix <= 6 && prefix < line.size() && line[prefix] == ' ');
			if (isHeading)
				line.erase(0, prefix + 1);

			if (line.starts_with("* ") || line.starts_with("- "))
				line.replace(0, 2, "• ");

			size_t marker = 0;
			while ((marker = line.find("**", marker)) != string::npos) {
				const size_t close = line.find("**", marker + 2);
				if (close == string::npos)
					break;

				isHeading |= (marker == 0 && close + 2 == line.size());
				line.erase(close, 2);
				line.erase(marker, 2);
				marker = close - 2;
			}
		}

		PushID(static_cast<int>(start));
		if (isHeading && bottom > startPos.y)
			bottom += 4.0f;

		PushFont(isHeading ? boldFont : regularFont, isHeading ? 18.5f : 17.5f);

		const float height = ImMax(GetTextLineHeight(), CalcTextSize(line.c_str(), nullptr, false, width).y) + 1.0f;
		SetCursorScreenPos({startPos.x, bottom});

		PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, 0.0f});
		PushStyleColor(ImGuiCol_FrameBg, 0u);

		InputTextMultiline("##line", line.data(), line.size() + 1, {width, height},
							ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
		RegisterInputItem();

		PopStyleColor();
		PopStyleVar();
		PopFont();
		PopID();

		bottom += height;
		if (end == string::npos)
			break;

		start = end + 1;
	}

	return bottom;
}
