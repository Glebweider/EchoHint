#pragma once
#include "ui/UiState.h"
#include <d3d11.h>
#include <windows.h>

void SetCaptureDevice(ID3D11Device* device);
bool CaptureScreenRegionToPng(RECT virtualRect, AttachedImage& outImage);
void ReleaseAttachedImage(AttachedImage& image);
#include <filesystem>

ID3D11ShaderResourceView* LoadFilePreview(const std::filesystem::path& path, int& width, int& height);
