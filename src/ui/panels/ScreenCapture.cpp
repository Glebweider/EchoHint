#include "ScreenCapture.h"
#include <wincodec.h>
#include <cstdio>
#include <vector>


namespace {
	ID3D11Device* gCaptureDevice = nullptr;

	bool EncodeHBitmapToPng(HBITMAP bitmap, int width, int height, std::vector<uint8_t>& outPng) {
		IWICImagingFactory* factory = nullptr;
		HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
		if (FAILED(hr))
			return false;

		IStream* stream = nullptr;
		IWICBitmap* wicBitmap = nullptr;
		IWICBitmapEncoder* encoder = nullptr;
		IWICBitmapFrameEncode* frame = nullptr;
		bool ok = false;

		do {
			if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)))
				break;

			if (FAILED(factory->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapIgnoreAlpha, &wicBitmap)))
				break;

			if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)))
				break;

			if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache)))
				break;

			if (FAILED(encoder->CreateNewFrame(&frame, nullptr)))
				break;

			if (FAILED(frame->Initialize(nullptr)))
				break;

			if (FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height))))
				break;

			WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
			if (FAILED(frame->SetPixelFormat(&format)))
				break;

			if (FAILED(frame->WriteSource(wicBitmap, nullptr)))
				break;

			if (FAILED(frame->Commit()) || FAILED(encoder->Commit()))
				break;

			HGLOBAL hMem = nullptr;
			if (FAILED(GetHGlobalFromStream(stream, &hMem)) || !hMem)
				break;

			const SIZE_T size = GlobalSize(hMem);
			const void* data = GlobalLock(hMem);
			if (data && size > 0) {
				outPng.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
				ok = true;
			}
			if (data)
				GlobalUnlock(hMem);
		} while (false);

		if (frame) frame->Release();
		if (encoder) encoder->Release();
		if (wicBitmap) wicBitmap->Release();
		if (stream) stream->Release();
		factory->Release();

		return ok;
	}

	ID3D11ShaderResourceView* CreateTextureFromBitmap(ID3D11Device* device, HDC hdc, HBITMAP bitmap, int width, int height) {
		if (!device)
			return nullptr;

		BITMAPINFO bmi{};
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = width;
		bmi.bmiHeader.biHeight = -height;
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;

		std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
		if (!GetDIBits(hdc, bitmap, 0, static_cast<UINT>(height), pixels.data(), &bmi, DIB_RGB_COLORS))
			return nullptr;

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
		ID3D11Texture2D* tex = nullptr;
		if (FAILED(device->CreateTexture2D(&desc, &subData, &tex)))
			return nullptr;

		ID3D11ShaderResourceView* srv = nullptr;
		device->CreateShaderResourceView(tex, nullptr, &srv);
		tex->Release();
		return srv;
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

	const bool blitted = BitBlt(memDc, 0, 0, width, height, screenDc, virtualRect.left, virtualRect.top,
								SRCCOPY | CAPTUREBLT) != FALSE;

	bool encoded = false;
	if (blitted) {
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
#include <wrl/client.h>
#include <algorithm>

ID3D11ShaderResourceView* LoadFilePreview(const std::filesystem::path& path, int& width, int& height) {
	using Microsoft::WRL::ComPtr;

	if (!gCaptureDevice)
		return nullptr;

	ComPtr<IWICImagingFactory> factory;
	ComPtr<IWICBitmapDecoder> decoder;
	ComPtr<IWICBitmapFrameDecode> frame;
	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(factory.GetAddressOf()))) ||
		FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
			WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf())) ||
		FAILED(decoder->GetFrame(0, frame.GetAddressOf())))
		return nullptr;

	UINT sourceWidth, sourceHeight;
	if (FAILED(frame->GetSize(&sourceWidth, &sourceHeight)) || !sourceWidth || !sourceHeight)
		return nullptr;

	const double scale = std::min(1.0, 480.0 / std::max(sourceWidth, sourceHeight));
	width = std::max(1, static_cast<int>(sourceWidth * scale));
	height = std::max(1, static_cast<int>(sourceHeight * scale));

	ComPtr<IWICBitmapScaler> scaler;
	ComPtr<IWICFormatConverter> converter;
	if (FAILED(factory->CreateBitmapScaler(scaler.GetAddressOf())) ||
		FAILED(scaler->Initialize(frame.Get(), width, height, WICBitmapInterpolationModeFant)) ||
		FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
		FAILED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
			nullptr, 0, WICBitmapPaletteTypeCustom)))
		return nullptr;

	std::vector<BYTE> pixels(width * height * 4);
	if (FAILED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data())))
		return nullptr;

	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

	D3D11_SUBRESOURCE_DATA data{pixels.data(), static_cast<UINT>(width * 4), 0};
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> view;
	if (FAILED(gCaptureDevice->CreateTexture2D(&desc, &data, texture.GetAddressOf())) ||
		FAILED(gCaptureDevice->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())))
		return nullptr;

	return view.Detach();
}
