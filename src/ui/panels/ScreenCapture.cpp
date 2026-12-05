#include "ui/panels/ScreenCapture.h"
#include "core/Log.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <vector>

namespace {
	using std::vector, std::min, std::max, std::filesystem::path;
	using Microsoft::WRL::ComPtr;

	ID3D11Device* gCaptureDevice = nullptr;

	// Кодирует Windows HBITMAP в массив байтов PNG через WIC (Windows Imaging Component).
	bool EncodeHBitmapToPng(HBITMAP bitmap, int width, int height, vector<uint8_t>& outPng) {
		ComPtr<IWICImagingFactory> factory;
		if (FAILED(
			CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()
			))))
			return false;

		ComPtr<IStream> stream;
		ComPtr<IWICBitmap> wicBitmap;
		ComPtr<IWICBitmapEncoder> encoder;
		ComPtr<IWICBitmapFrameEncode> frame;

		if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.GetAddressOf())) ||
			FAILED(factory->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapIgnoreAlpha, wicBitmap.GetAddressOf())) ||
			FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) ||
			FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
			FAILED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) ||
			FAILED(frame->Initialize(nullptr)) ||
			FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height))))
			return false;

		WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
		if (FAILED(frame->SetPixelFormat(&format)) ||
			FAILED(frame->WriteSource(wicBitmap.Get(), nullptr)) ||
			FAILED(frame->Commit()) ||
			FAILED(encoder->Commit()))
			return false;

		HGLOBAL hMem = nullptr;
		if (FAILED(GetHGlobalFromStream(stream.Get(), &hMem)) || !hMem)
			return false;

		const SIZE_T size = GlobalSize(hMem);
		const void* data = GlobalLock(hMem);
		bool ok = false;
		if (data && size > 0) {
			outPng.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
			ok = true;
		}

		if (data)
			GlobalUnlock(hMem);

		return ok;
	}

	ID3D11ShaderResourceView* CreateTextureFromBitmap(ID3D11Device* device, HDC hdc, HBITMAP bitmap, int width,
													int height) {
		if (!device)
			return nullptr;

		BITMAPINFO bmi{};
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = width;
		bmi.bmiHeader.biHeight = -height; // Отрицательная высота = порядок строк сверху вниз.
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;

		vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
		if (!GetDIBits(hdc, bitmap, 0, static_cast<UINT>(height), pixels.data(), &bmi, DIB_RGB_COLORS))
			return nullptr;

		// Выставляем альфа-канал в 255, чтобы картинка в ImGui была полностью непрозрачной.
		for (size_t i = 3; i < pixels.size(); i += 4) {
			pixels[i] = 255;
		}

		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = static_cast<UINT>(width);
		desc.Height = static_cast<UINT>(height);
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA subData{pixels.data(), static_cast<UINT>(width * 4), 0};
		ComPtr<ID3D11Texture2D> tex;
		ComPtr<ID3D11ShaderResourceView> srv;
		if (FAILED(device->CreateTexture2D(&desc, &subData, tex.GetAddressOf())) || FAILED(
			device->CreateShaderResourceView(tex.Get(), nullptr, srv.GetAddressOf())))
			return nullptr;

		return srv.Detach();
	}
}

void SetCaptureDevice(ID3D11Device* device) {
	gCaptureDevice = device;
}

void ReleaseAttachedImage(AttachedImage& image) {
	if (image.texture) {
		image.texture->Release();
		image.texture = nullptr;
	}
}

bool CaptureScreenRegionToPng(RECT virtualRect, AttachedImage& outImage) {
	const int width = virtualRect.right - virtualRect.left;
	const int height = virtualRect.bottom - virtualRect.top;
	if (width < 8 || height < 8)
		return false;

	HDC screenDc = GetDC(nullptr);
	if (!screenDc)
		return false;

	HDC memDc = CreateCompatibleDC(screenDc);
	HBITMAP bitmap = CreateCompatibleBitmap(screenDc, width, height);
	HGDIOBJ oldObj = SelectObject(memDc, bitmap);

	const bool copied = BitBlt(memDc, 0, 0, width, height, screenDc, virtualRect.left, virtualRect.top,
								SRCCOPY | CAPTUREBLT) != FALSE;

	bool encoded = false;
	if (copied) {
		outImage.width = width;
		outImage.height = height;

		char nameBuf[64]{};
		snprintf(nameBuf, sizeof(nameBuf), "screen_%dx%d.png", width, height);
		outImage.name = nameBuf;

		encoded = EncodeHBitmapToPng(bitmap, width, height, outImage.pngBytes);
		if (encoded)
			outImage.texture = CreateTextureFromBitmap(gCaptureDevice, screenDc, bitmap, width, height);
	}

	SelectObject(memDc, oldObj);
	DeleteDC(memDc);
	ReleaseDC(nullptr, screenDc);
	DeleteObject(bitmap);
	return encoded;
}

ID3D11ShaderResourceView* LoadFilePreview(const path& path, int& width, int& height) {
	if (!gCaptureDevice)
		return nullptr;

	ComPtr<IWICImagingFactory> factory;
	ComPtr<IWICBitmapDecoder> decoder;
	ComPtr<IWICBitmapFrameDecode> frame;
	if (FAILED(
			CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()
			))) ||
		FAILED(
			factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
				decoder.GetAddressOf())) ||
		FAILED(decoder->GetFrame(0, frame.GetAddressOf())))
		return nullptr;

	UINT sourceWidth = 0;
	UINT sourceHeight = 0;
	if (FAILED(frame->GetSize(&sourceWidth, &sourceHeight)) || !sourceWidth || !sourceHeight)
		return nullptr;

	const double scale = min(1.0, 480.0 / max(sourceWidth, sourceHeight));
	width = max(1, static_cast<int>(sourceWidth * scale));
	height = max(1, static_cast<int>(sourceHeight * scale));

	ComPtr<IWICBitmapScaler> scaler;
	ComPtr<IWICFormatConverter> converter;
	if (FAILED(factory->CreateBitmapScaler(scaler.GetAddressOf())) ||
		FAILED(
			scaler->Initialize(frame.Get(), static_cast<UINT>(width), static_cast<UINT>(height),
				WICBitmapInterpolationModeFant)) ||
		FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
		FAILED(
			converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0,
				WICBitmapPaletteTypeCustom)))
		return nullptr;

	vector<BYTE> pixels(static_cast<size_t>(width) * height * 4);
	if (FAILED(
		converter->CopyPixels(nullptr, static_cast<UINT>(width * 4), static_cast<UINT>(pixels.size()), pixels.data())))
		return nullptr;

	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = static_cast<UINT>(width);
	desc.Height = static_cast<UINT>(height);
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

	D3D11_SUBRESOURCE_DATA data{pixels.data(), static_cast<UINT>(width * 4), 0};
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> view;
	if (FAILED(gCaptureDevice->CreateTexture2D(&desc, &data, texture.GetAddressOf())) || FAILED(
		gCaptureDevice->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())))
		return nullptr;

	return view.Detach();
}
