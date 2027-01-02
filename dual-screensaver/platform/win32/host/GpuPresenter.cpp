#include "GpuPresenter.h"
#include "ScreensaverRegistry.h"
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dcomp.lib")

using Microsoft::WRL::ComPtr;

namespace {

constexpr std::array<int, 3> SHOWN_BY_GPU = { 2, 37, 51 }; // Matrix, Stone Dungeon, Blood
constexpr UINT BUFFERS = 2;
constexpr DXGI_FORMAT FORMAT = DXGI_FORMAT_B8G8R8A8_UNORM;

struct Device {
	ComPtr<ID3D11Device> d3d;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<IDXGIFactory2> factory;
	ComPtr<IDCompositionDevice> composition;
};

bool s_gaveUp = false;

// Microsoft's software renderer stands in when there is no graphics driver; GDI is cheaper than that.
bool IsSoftware(IDXGIAdapter* adapter)
{
	ComPtr<IDXGIAdapter1> adapter1;
	DXGI_ADAPTER_DESC1 desc = {};
	return FAILED(adapter->QueryInterface(IID_PPV_ARGS(&adapter1))) || FAILED(adapter1->GetDesc1(&desc)) ||
	       (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || (desc.VendorId == 0x1414 && desc.DeviceId == 0x8c);
}

bool CreateDevice(Device& device)
{
	if (GetSystemMetrics(SM_REMOTESESSION)) return false;
	constexpr UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED |
	                       D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
	ComPtr<IDXGIDevice> dxgi;
	ComPtr<IDXGIAdapter> adapter;
	return SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
	                                   &device.d3d, nullptr, &device.context)) &&
	       SUCCEEDED(device.d3d.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && !IsSoftware(adapter.Get()) &&
	       SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&device.factory))) &&
	       SUCCEEDED(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&device.composition)));
}

// Shared by all windows, or null when there is no usable graphics card.
Device* GetDevice()
{
	static Device device;
	static const bool created = CreateDevice(device);
	return created && !s_gaveUp ? &device : nullptr;
}

} // namespace

struct GpuPresenter::Parts {
	Device* device = nullptr;
	bool transparent = false;
	ComPtr<IDCompositionTarget> target;
	ComPtr<IDCompositionVisual> visual;
	ComPtr<IDXGISwapChain1> chain;
	ComPtr<ID3D11Texture2D> picture; // in memory the processor draws into and the graphics card reads
	int width = 0, height = 0;
	int windowW = 0, windowH = 0;
	std::vector<IRect> lastChanged; // the other buffer of the chain does not have this yet

	bool Resize(int w, int h)
	{
		width = height = 0;
		chain.Reset();
		picture.Reset();

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = w;
		desc.Height = h;
		desc.MipLevels = desc.ArraySize = 1;
		desc.Format = FORMAT;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
		if (FAILED(device->d3d->CreateTexture2D(&desc, nullptr, &picture))) return false;

		DXGI_SWAP_CHAIN_DESC1 chainDesc = {};
		chainDesc.Width = w;
		chainDesc.Height = h;
		chainDesc.Format = FORMAT;
		chainDesc.SampleDesc.Count = 1;
		chainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		chainDesc.BufferCount = BUFFERS;
		chainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
		chainDesc.AlphaMode = transparent ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE;
		if (FAILED(device->factory->CreateSwapChainForComposition(device->d3d.Get(), &chainDesc, nullptr, &chain))) return false;
		if (FAILED(visual->SetContent(chain.Get()))) return false;
		width = w;
		height = h;
		return true;
	}

	// Low-resolution pictures keep their hard pixel edges.
	bool FillWindow(int w, int h)
	{
		const D2D1_MATRIX_3X2_F scale = { static_cast<float>(w) / width, 0.0f, 0.0f, static_cast<float>(h) / height, 0.0f, 0.0f };
		if (FAILED(visual->SetTransform(scale)) ||
		    FAILED(visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR)) ||
		    FAILED(device->composition->Commit())) return false;
		windowW = w;
		windowH = h;
		return true;
	}
};

bool GpuPresenter::Shows(const ScreensaverDef* def)
{
	return def && std::find(SHOWN_BY_GPU.begin(), SHOWN_BY_GPU.end(), def->id) != SHOWN_BY_GPU.end() && GetDevice();
}

void GpuPresenter::GiveUp()
{
	s_gaveUp = true;
}

GpuPresenter::GpuPresenter() : parts(std::make_unique<Parts>()) {}
GpuPresenter::~GpuPresenter() = default;

std::unique_ptr<GpuPresenter> GpuPresenter::Create(HWND hwnd, bool transparent)
{
	Device* device = GetDevice();
	if (!device) return nullptr;
	std::unique_ptr<GpuPresenter> presenter(new GpuPresenter());
	Parts& p = *presenter->parts;
	p.device = device;
	p.transparent = transparent;
	if (FAILED(device->composition->CreateTargetForHwnd(hwnd, TRUE, &p.target)) ||
	    FAILED(device->composition->CreateVisual(&p.visual)) || FAILED(p.target->SetRoot(p.visual.Get()))) return nullptr;
	return presenter;
}

Frame GpuPresenter::Begin(int width, int height, int windowW, int windowH, bool& isNew)
{
	Parts& p = *parts;
	isNew = p.width != width || p.height != height;
	if (isNew) {
		if (!p.Resize(width, height)) return {};
		p.lastChanged.assign(1, { 0, 0, width, height });
	}
	if ((isNew || p.windowW != windowW || p.windowH != windowH) && !p.FillWindow(windowW, windowH)) return {};

	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(p.device->context->Map(p.picture.Get(), 0, D3D11_MAP_READ_WRITE, 0, &mapped))) return {};
	return { static_cast<uint32_t*>(mapped.pData), width, height, static_cast<int>(mapped.RowPitch / sizeof(uint32_t)) };
}

bool GpuPresenter::End(const std::vector<IRect>& changed)
{
	Parts& p = *parts;
	p.device->context->Unmap(p.picture.Get(), 0);
	if (changed.empty()) return true;

	ComPtr<ID3D11Texture2D> buffer;
	if (FAILED(p.chain->GetBuffer(0, IID_PPV_ARGS(&buffer)))) return false;
	auto copy = [&](const IRect& r) {
		const D3D11_BOX box = { static_cast<UINT>(r.left), static_cast<UINT>(r.top), 0, static_cast<UINT>(r.right), static_cast<UINT>(r.bottom), 1 };
		p.device->context->CopySubresourceRegion(buffer.Get(), 0, box.left, box.top, 0, p.picture.Get(), 0, &box);
	};
	for (const IRect& r : p.lastChanged) copy(r);
	std::vector<RECT> dirty;
	for (const IRect& r : changed) {
		copy(r);
		dirty.push_back({ r.left, r.top, r.right, r.bottom });
	}
	p.lastChanged = changed;

	DXGI_PRESENT_PARAMETERS parameters = {};
	parameters.DirtyRectsCount = static_cast<UINT>(dirty.size());
	parameters.pDirtyRects = dirty.data();
	return SUCCEEDED(p.chain->Present1(1, 0, &parameters));
}
