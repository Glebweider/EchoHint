#pragma once
#include <string>
#include <vector>
#include <filesystem>


struct ChatRequest {
	bool local = true;
	std::string model;
	std::string token;
	std::string instruction;
	std::string question;
	std::vector<std::filesystem::path> files;
	std::vector<std::vector<unsigned char>> images;
};

std::string RequestChatAnswer(ChatRequest request);
