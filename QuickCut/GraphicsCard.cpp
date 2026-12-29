#include "GraphicsCard.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#include <d3d11.h>
#include <d3dcompiler.h>

#include "ClipRenderer.h"
#include "Language.h"
#include "Settings.h"

#pragma comment(lib, "d3d11.lib")






namespace QuickCut
{
	/* All steps have the same inputs: up to three pictures, the color grid and eight times four numbers. */
	static const char* const shaderText = R"(
Texture2D<float4> first : register(t0);
Texture2D<float4> second : register(t1);
Texture2D<float4> third : register(t2);
Texture3D<float4> grid : register(t3);
SamplerState linearSampler : register(s0);
cbuffer Numbers : register(b0) { float4 v[8]; };

float4 FullVS(uint id : SV_VertexID) : SV_Position
{
	return float4(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0, 0.0, 1.0);
}

float Luma(float3 color)
{
	return dot(color, float3(0.2126, 0.7152, 0.0722));
}

float Soft(float from, float to, float value)
{
	float t = saturate((value - from) / (to - from));
	return t * t * (3.0 - 2.0 * t);
}

float4 CopyPS(float4 position : SV_Position) : SV_Target
{
	int x = (int)position.x;
	if (v[0].x > 0.5)
		x = (int)v[0].y - 1 - x;
	return first.Load(int3(x, (int)position.y, 0));
}

float4 KeyPS(float4 position : SV_Position) : SV_Target
{
	int x = (int)position.x;
	if (v[0].x > 0.5)
		x = (int)v[0].y - 1 - x;
	float4 pixel = first.Load(int3(x, (int)position.y, 0));
	float3 color = pixel.rgb * 255.0;
	float cb = dot(color, float3(-0.1687, -0.3313, 0.5));
	float cr = dot(color, float3(0.5, -0.4187, -0.0813));
	float distanceToKey = length(float2(cb - v[1].x, cr - v[1].y));
	float inner = v[1].w;
	float outer = v[2].x;
	float part = Soft(inner, outer, distanceToKey);
	float light = Luma(color);
	float hold = Soft(outer, outer * 2.0, distanceToKey);
	if (v[2].w > 0.5)
	{
		if (v[2].z < 0.5)
			color.r = min(color.r, max(color.g, color.b) + max(0.0, color.r - max(color.g, color.b)) * hold);
		else if (v[2].z < 1.5)
			color.g = min(color.g, max(color.r, color.b) + max(0.0, color.g - max(color.r, color.b)) * hold);
		else
			color.b = min(color.b, max(color.r, color.g) + max(0.0, color.b - max(color.r, color.g)) * hold);
	}
	float dark = v[2].y * Soft(0.05, 0.8, 1.0 - light / v[1].z) * (1.0 - part);
	if (dark > part)
	{
		color = float3(0.0, 0.0, 0.0);
		part = dark;
	}
	float4 result = float4(color / 255.0, pixel.a * part);
	if (distanceToKey >= outer * 2.0)
		result = pixel;
	return result;
}

float4 GridPS(float4 position : SV_Position) : SV_Target
{
	float4 pixel = first.Load(int3((int2)position.xy, 0));
	float3 place = pixel.rgb * v[0].x + v[0].y;
	return float4(grid.SampleLevel(linearSampler, place, 0.0).rgb, pixel.a);
}

float4 LumaPS(float4 position : SV_Position) : SV_Target
{
	float light = Luma(first.Load(int3((int2)position.xy, 0)).rgb);
	return float4(light, light, light, 1.0);
}

float4 BlurPS(float4 position : SV_Position) : SV_Target
{
	float2 center = position.xy * v[0].xy;
	float2 way = v[0].zw;
	float radius = v[1].x;
	float4 sum = first.SampleLevel(linearSampler, center, 0.0);
	for (int i = 0; i < 32; i++)
	{
		/* Two pixels at once from between them, and the last one alone. */
		float from = i * 2.0 + 1.0;
		float weight = from + 1.0 <= radius ? 2.0 : from <= radius ? 1.0 : 0.0;
		float reach = weight > 1.5 ? from + 0.5 : from;
		sum += (first.SampleLevel(linearSampler, center + way * reach, 0.0) + first.SampleLevel(linearSampler, center - way * reach, 0.0)) * weight;
	}
	return sum / (radius * 2.0 + 1.0);
}

float4 DetailPS(float4 position : SV_Position) : SV_Target
{
	int3 place = int3((int2)position.xy, 0);
	float4 pixel = first.Load(place);
	float light = Luma(pixel.rgb);
	float detail = (light - second.Load(place).r) * v[0].x;
	if (v[0].y > 0.5)
		detail *= 1.0 - abs(light * 255.0 - 128.0) / 160.0;
	return float4(saturate(pixel.rgb + detail), pixel.a);
}

uint Hash(uint value)
{
	value = value ^ (value >> 16);
	value = value * 0x45D9F3Bu;
	value = value ^ (value >> 16);
	value = value * 0x45D9F3Bu;
	return value ^ (value >> 16);
}

float4 FinishPS(float4 position : SV_Position) : SV_Target
{
	int2 place = (int2)position.xy;
	float4 pixel = first.Load(int3(place, 0));
	float2 away = float2(place) - v[0].xy;
	float part = dot(away, away) / v[0].z;
	float shade = part * part * (3.0 - 2.0 * part);
	float noise = 0.0;
	if (v[1].y > 0.004)
	{
		uint size = (uint)v[1].z;
		uint number = Hash((uint)place.x / size + (uint)place.y / size * 8191u + (uint)v[1].w * 131071u);
		noise = (float(number & 0xFFu) / 127.5 - 1.0) * v[1].y * 34.0 / 255.0;
	}
	if (v[2].y > 0.0001)
	{
		/* The grain of a look: every pixel of every picture gets its own value, like noise=allf=t+u. */
		uint lookNumber = Hash((uint)place.x + (uint)place.y * 8191u + ((uint)v[1].w + 7919u) * 131071u);
		noise += (float(lookNumber & 0xFFu) / 127.5 - 1.0) * v[2].y;
	}
	float3 color = pixel.rgb;
	if (v[1].x > 0.0)
		color = color * (1.0 - v[1].x * 0.95 * shade);
	else
		color = color + (1.0 - color) * -v[1].x * 0.85 * shade;
	if (v[2].x > 0.0001)
	{
		/* The vignette of a look: cos(angle * distance)^4, as in FFmpeg's vignette filter. */
		float distance = sqrt(dot(away, away) / v[0].z);
		color *= pow(max(0.0, cos(v[2].x * distance)), 4.0);
	}
	return float4(saturate(color + noise), pixel.a);
}

float4 MixPS(float4 position : SV_Position) : SV_Target
{
	int3 place = int3((int2)position.xy, 0);
	float4 before = first.Load(place);
	return float4(lerp(before.rgb, second.Load(place).rgb, third.Load(place).r), before.a);
}

float4 CoverPS(float4 position : SV_Position) : SV_Target
{
	int2 place = (int2)position.xy;
	float4 pixel = first.Load(int3(place, 0));
	if (v[1].x > 0.5)
		pixel.a *= second.Load(int3(place, 0)).r;
	if (place.x < (int)v[0].x || place.y < (int)v[0].y || place.x >= (int)v[0].z || place.y >= (int)v[0].w)
		pixel.a = 0.0;
	return float4(pixel.rgb * pixel.a, pixel.a);
}

float4 HalfPS(float4 position : SV_Position) : SV_Target
{
	int2 place = (int2)position.xy * 2;
	return (first.Load(int3(place, 0)) + first.Load(int3(place + int2(1, 0), 0)) + first.Load(int3(place + int2(0, 1), 0)) + first.Load(int3(place + int2(1, 1), 0))) * 0.25;
}

float4 Fetch(int2 place, int2 size)
{
	float4 result = float4(0.0, 0.0, 0.0, 0.0);
	if (place.x >= 0 && place.y >= 0 && place.x < size.x && place.y < size.y)
		result = first.Load(int3(place, 0));
	return result;
}

float Blend(int mode, float below, float above)
{
	float result = above;
	if (mode == 1)
		result = min(below, above);
	else if (mode == 2)
		result = below * above;
	else if (mode == 3)
		result = above <= 0.0 ? (below >= 1.0 ? 1.0 : 0.0) : 1.0 - min(1.0, (1.0 - below) / max(above, 0.00001));
	else if (mode == 4)
		result = max(below, above);
	else if (mode == 5)
		result = below + above - below * above;
	else if (mode == 6)
		result = above >= 1.0 ? (below <= 0.0 ? 0.0 : 1.0) : min(1.0, below / max(1.0 - above, 0.00001));
	else if (mode == 7)
		result = below < 0.5 ? 2.0 * below * above : 1.0 - 2.0 * (1.0 - below) * (1.0 - above);
	else if (mode == 8)
		result = (1.0 - 2.0 * above) * below * below + 2.0 * above * below;
	else if (mode == 9)
		result = above < 0.5 ? 2.0 * below * above : 1.0 - 2.0 * (1.0 - below) * (1.0 - above);
	else if (mode == 10)
		result = abs(below - above);
	return result;
}

float4 PaintPS(float4 position : SV_Position) : SV_Target
{
	float2 size = v[0].xy;
	float2 away = position.xy - v[1].xy;
	float2 turned = float2(away.x * v[2].x - away.y * v[2].y, away.x * v[2].y + away.y * v[2].x);
	float2 place = turned * v[1].zw + size * 0.5 - 0.5;
	float2 corner = floor(place);
	float2 part = place - corner;
	int2 base = (int2)corner;
	int2 limit = (int2)size;
	float4 top = lerp(Fetch(base, limit), Fetch(base + int2(1, 0), limit), part.x);
	float4 bottom = lerp(Fetch(base + int2(0, 1), limit), Fetch(base + int2(1, 1), limit), part.x);
	float4 color = lerp(top, bottom, part.y);
	if (v[3].x > 0.5)
		return float4(saturate(color.rgb), 1.0);
	float3 below = second.Load(int3((int2)position.xy, 0)).rgb;
	float opacity = v[0].z;
	int mode = (int)v[0].w;
	float3 result = color.rgb * opacity + below * (1.0 - color.a * opacity);
	if (mode > 0)
	{
		float3 above = saturate(color.rgb / max(color.a, 0.0001));
		float3 mixed = float3(Blend(mode, below.r, above.r), Blend(mode, below.g, above.g), Blend(mode, below.b, above.b));
		result = below + (mixed - below) * color.a * opacity;
	}
	return float4(saturate(result), 1.0);
}
)";

	enum class Step
	{
		Copy,
		Key,
		Grid,
		Luma,
		Blur,
		Detail,
		Finish,
		Mix,
		Cover,
		Half,
		Paint,
		Count,
	};

	static const char* const stepNames[(int)Step::Count] = { "CopyPS", "KeyPS", "GridPS", "LumaPS", "BlurPS", "DetailPS", "FinishPS", "MixPS", "CoverPS", "HalfPS", "PaintPS" };




	template <class T> static void Release(T*& object)
	{
		if (object != nullptr)
			object->Release();
		object = nullptr;
	}




	struct GraphicsCard::Device
	{
		struct Surface
		{
			ID3D11Texture2D* texture = nullptr;
			ID3D11ShaderResourceView* input = nullptr;
			ID3D11RenderTargetView* output = nullptr;
			int width = 0;
			int height = 0;
			bool isGray = false;
			bool isUsed = false;
		};

		std::mutex mutex;
		HMODULE compiler = nullptr;
		ID3D11Device* device = nullptr;
		ID3D11DeviceContext* context = nullptr;
		ID3D11VertexShader* vertexShader = nullptr;
		ID3D11PixelShader* steps[(int)Step::Count] = {};
		ID3D11Buffer* numbers = nullptr;
		ID3D11SamplerState* sampler = nullptr;
		ID3D11RasterizerState* rasterizer = nullptr;
		ID3D11Texture3D* gridTexture = nullptr;
		ID3D11ShaderResourceView* gridInput = nullptr;
		ID3D11Texture2D* reading = nullptr;
		int readingWidth = 0;
		int readingHeight = 0;
		std::vector<std::unique_ptr<Surface>> surfaces;
		std::vector<float> shownGrid;

		~Device()
		{
			for (std::unique_ptr<Surface>& surface : this->surfaces)
			{
				QuickCut::Release(surface->output);
				QuickCut::Release(surface->input);
				QuickCut::Release(surface->texture);
			}
			QuickCut::Release(this->reading);
			QuickCut::Release(this->gridInput);
			QuickCut::Release(this->gridTexture);
			QuickCut::Release(this->rasterizer);
			QuickCut::Release(this->sampler);
			QuickCut::Release(this->numbers);
			for (ID3D11PixelShader*& step : this->steps)
				QuickCut::Release(step);
			QuickCut::Release(this->vertexShader);
			QuickCut::Release(this->context);
			QuickCut::Release(this->device);
			if (this->compiler != nullptr)
				FreeLibrary(this->compiler);
		}

		bool Compile(const char* entry, const char* target, ID3DBlob*& code) const
		{
			pD3DCompile compile = (pD3DCompile)(void*)GetProcAddress(this->compiler, "D3DCompile");
			ID3DBlob* errors = nullptr;
			code = nullptr;
			HRESULT result = compile != nullptr ? compile(shaderText, std::strlen(shaderText), nullptr, nullptr, nullptr, entry, target, 0, 0, &code, &errors) : E_FAIL;
			if (errors != nullptr && FAILED(result))
				OutputDebugStringA((const char*)errors->GetBufferPointer());
			QuickCut::Release(errors);
			return SUCCEEDED(result) && code != nullptr;
		}

		/* A picture that isn't used by another step of this task. */
		Surface* GetSurface(int width, int height, bool isGray)
		{
			for (std::unique_ptr<Surface>& surface : this->surfaces)
			{
				if (surface->isUsed == false && surface->width == width && surface->height == height && surface->isGray == isGray)
				{
					surface->isUsed = true;
					return surface.get();
				}
			}

			/* Sizes nobody needs anymore don't fill the memory of the card. */
			if (this->surfaces.size() > 40)
			{
				for (size_t i = this->surfaces.size(); i-- > 0;)
				{
					if (this->surfaces[i]->isUsed)
						continue;
					QuickCut::Release(this->surfaces[i]->output);
					QuickCut::Release(this->surfaces[i]->input);
					QuickCut::Release(this->surfaces[i]->texture);
					this->surfaces.erase(this->surfaces.begin() + (std::ptrdiff_t)i);
				}
			}

			std::unique_ptr<Surface> made = std::make_unique<Surface>();
			D3D11_TEXTURE2D_DESC description = {};
			description.Width = (UINT)width;
			description.Height = (UINT)height;
			description.MipLevels = 1;
			description.ArraySize = 1;
			description.Format = isGray ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
			description.SampleDesc.Count = 1;
			description.Usage = D3D11_USAGE_DEFAULT;
			description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
			if (FAILED(this->device->CreateTexture2D(&description, nullptr, &made->texture)) ||
				FAILED(this->device->CreateShaderResourceView(made->texture, nullptr, &made->input)) ||
				FAILED(this->device->CreateRenderTargetView(made->texture, nullptr, &made->output)))
			{
				QuickCut::Release(made->input);
				QuickCut::Release(made->texture);
				return nullptr;
			}

			made->width = width;
			made->height = height;
			made->isGray = isGray;
			made->isUsed = true;
			this->surfaces.push_back(std::move(made));
			return this->surfaces.back().get();
		}

		Surface* Load(const BYTE* pixels, int width, int height, bool isGray)
		{
			Surface* surface = this->GetSurface(width, height, isGray);
			if (surface != nullptr)
				this->context->UpdateSubresource(surface->texture, 0, nullptr, pixels, (UINT)(width * (isGray ? 1 : 4)), 0);
			return surface;
		}

		/* The result of a step in a new picture. The ones that went in are only given back by the caller. */
		Surface* Run(Step step, int width, int height, bool isGray, const Surface* first, const Surface* second, const Surface* third, const std::vector<float>& values)
		{
			Surface* target = first != nullptr ? this->GetSurface(width, height, isGray) : nullptr;
			if (target == nullptr)
				return nullptr;

			float all[32] = {};
			std::copy(values.begin(), values.begin() + (std::ptrdiff_t)std::min((size_t)32, values.size()), all);
			this->context->UpdateSubresource(this->numbers, 0, nullptr, all, 0, 0);

			ID3D11ShaderResourceView* nothing[4] = {};
			this->context->PSSetShaderResources(0, 4, nothing);
			this->context->OMSetRenderTargets(1, &target->output, nullptr);
			ID3D11ShaderResourceView* inputs[4] = { first->input, second != nullptr ? second->input : nullptr, third != nullptr ? third->input : nullptr, this->gridInput };
			this->context->PSSetShaderResources(0, 4, inputs);
			D3D11_VIEWPORT view = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
			this->context->RSSetViewports(1, &view);
			this->context->PSSetShader(this->steps[(int)step], nullptr, 0);
			this->context->Draw(3, 0);
			return target;
		}

		/* Like BlurChannels: two times along the rows and the columns. */
		Surface* Blur(Surface* source, int radius)
		{
			Surface* current = source;
			for (int pass = 0; pass < 4 && current != nullptr; pass++)
			{
				bool isRow = pass % 2 == 0;
				int reach = std::min(radius, (isRow ? source->width : source->height) - 1);
				Surface* next = this->Run(Step::Blur, source->width, source->height, source->isGray, current, nullptr, nullptr, { 1.0f / source->width, 1.0f / source->height, isRow ? 1.0f / source->width : 0.0f, isRow ? 0.0f : 1.0f / source->height, (float)reach });
				if (current != source)
					current->isUsed = false;
				current = next;
			}
			return current;
		}
	};
}




QuickCut::GraphicsCard::GraphicsCard() = default;

QuickCut::GraphicsCard::~GraphicsCard() = default;

bool QuickCut::GraphicsCard::Open()
{
	std::unique_ptr<Device> made = std::make_unique<Device>();
	made->compiler = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	D3D_FEATURE_LEVEL wanted[3] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
	if (made->compiler == nullptr || FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, wanted, 3, D3D11_SDK_VERSION, &made->device, nullptr, &made->context)))
		return false;

	ID3DBlob* code = nullptr;
	bool isGood = made->Compile("FullVS", "vs_4_0", code) && SUCCEEDED(made->device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &made->vertexShader));
	Release(code);
	for (int i = 0; i < (int)Step::Count && isGood; i++)
	{
		isGood = made->Compile(stepNames[i], "ps_4_0", code) && SUCCEEDED(made->device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &made->steps[i]));
		Release(code);
	}

	D3D11_BUFFER_DESC buffer = {};
	buffer.ByteWidth = 32 * sizeof(float);
	buffer.Usage = D3D11_USAGE_DEFAULT;
	buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	D3D11_RASTERIZER_DESC rasterizer = {};
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	rasterizer.DepthClipEnable = TRUE;
	if (isGood == false || FAILED(made->device->CreateBuffer(&buffer, nullptr, &made->numbers)) || FAILED(made->device->CreateSamplerState(&sampler, &made->sampler)) || FAILED(made->device->CreateRasterizerState(&rasterizer, &made->rasterizer)))
		return false;

	made->context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	made->context->VSSetShader(made->vertexShader, nullptr, 0);
	made->context->PSSetConstantBuffers(0, 1, &made->numbers);
	made->context->PSSetSamplers(0, 1, &made->sampler);
	made->context->RSSetState(made->rasterizer);
	this->device = std::move(made);
	return true;
}

bool QuickCut::GraphicsCard::Paint(const CardTask& task, int canvasWidth, int canvasHeight, std::vector<BYTE>& canvas)
{
	if (this->device == nullptr)
		return false;

	Device& card = *this->device;
	std::lock_guard<std::mutex> lock(card.mutex);
	int width = task.sourceWidth;
	int height = task.sourceHeight;
	if (width > 8192 || height > 8192 || canvasWidth > 8192 || canvasHeight > 8192 || std::max(task.softRadius, std::max(task.clarityRadius, task.sharpRadius)) > 64)
		return false;
	if (std::fabs(task.width) < 0.5f || std::fabs(task.height) < 0.5f || task.opacity <= 0.002f)
		return true;

	for (std::unique_ptr<Device::Surface>& surface : card.surfaces)
		surface->isUsed = false;

	using Surface = Device::Surface;
	Surface* picture = card.Load(task.source, width, height, false);
	auto replace = [](Surface*& surface, Surface* next)
	{
		if (surface != nullptr)
			surface->isUsed = false;
		surface = next;
	};
	float mirror = task.isMirrored ? 1.0f : 0.0f;
	if (task.isKeyed)
		replace(picture, card.Run(Step::Key, width, height, false, picture, nullptr, nullptr, { mirror, (float)width, 0.0f, 0.0f, task.key[0], task.key[1], task.key[2], task.key[3], task.key[4], task.key[5], task.key[6], task.key[7] }));
	else if (task.isMirrored)
		replace(picture, card.Run(Step::Copy, width, height, false, picture, nullptr, nullptr, { mirror, (float)width }));


	if (task.grid != nullptr && picture != nullptr)
	{
		size_t count = (size_t)task.gridSize * task.gridSize * task.gridSize * 3;
		if (card.shownGrid.size() != count || std::memcmp(card.shownGrid.data(), task.grid, count * sizeof(float)) != 0)
		{
			card.shownGrid.assign(task.grid, task.grid + count);
			std::vector<unsigned short> values(count / 3 * 4, 65535);
			for (size_t i = 0; i < count / 3; i++)
			{
				for (int channel = 0; channel < 3; channel++)
					values[i * 4 + channel] = (unsigned short)std::lround(std::max(0.0f, std::min(255.0f, task.grid[i * 3 + channel])) * 257.0f);
			}
			if (card.gridTexture == nullptr)
			{
				D3D11_TEXTURE3D_DESC description = {};
				description.Width = description.Height = description.Depth = (UINT)task.gridSize;
				description.MipLevels = 1;
				description.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
				description.Usage = D3D11_USAGE_DEFAULT;
				description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
				if (FAILED(card.device->CreateTexture3D(&description, nullptr, &card.gridTexture)) || FAILED(card.device->CreateShaderResourceView(card.gridTexture, nullptr, &card.gridInput)))
					return false;
			}
			card.context->UpdateSubresource(card.gridTexture, 0, nullptr, values.data(), (UINT)(task.gridSize * 8), (UINT)(task.gridSize * task.gridSize * 8));
		}

		Surface* changed = card.Run(Step::Grid, width, height, false, picture, nullptr, nullptr, { (task.gridSize - 1.0f) / task.gridSize, 0.5f / task.gridSize });
		if (changed != nullptr && task.softRadius > 0)
			replace(changed, card.Blur(changed, task.softRadius));
		auto addDetail = [&](int radius, float amount, bool isForMiddle)
		{
			Surface* light = card.Run(Step::Luma, width, height, true, changed, nullptr, nullptr, {});
			if (light != nullptr)
				replace(light, card.Blur(light, radius));
			replace(changed, light != nullptr ? card.Run(Step::Detail, width, height, false, changed, light, nullptr, { amount, isForMiddle ? 1.0f : 0.0f }) : nullptr);
			if (light != nullptr)
				light->isUsed = false;
		};
		if (task.clarityRadius > 0 && changed != nullptr)
			addDetail(task.clarityRadius, task.clarity, true);
		if (task.sharpRadius > 0 && changed != nullptr)
			addDetail(task.sharpRadius, task.sharpness, false);
		if (changed != nullptr && (std::fabs(task.vignette) >= 0.004f || task.grain >= 0.004f || std::fabs(task.lookVignette) >= 0.004f || task.lookGrain >= 0.004f))
			replace(changed, card.Run(Step::Finish, width, height, false, changed, nullptr, nullptr, { width * 0.5f, height * 0.5f, (width * (float)width + height * (float)height) * 0.25f, 0.0f, task.vignette, task.grain, (float)task.grainSize, (float)(task.seed & 0xFFFFFFu), task.lookVignette, task.lookGrain }));
		if (task.colorMask != nullptr && changed != nullptr)
		{
			Surface* mask = card.Load(task.colorMask, width, height, true);
			replace(changed, mask != nullptr ? card.Run(Step::Mix, width, height, false, picture, changed, mask, {}) : nullptr);
			if (mask != nullptr)
				mask->isUsed = false;
		}
		replace(picture, changed);
	}


	bool isFullCrop = task.crop[0] <= 0 && task.crop[1] <= 0 && task.crop[2] >= width && task.crop[3] >= height;
	if (picture != nullptr && (task.mask != nullptr || isFullCrop == false))
	{
		Surface* mask = task.mask != nullptr ? card.Load(task.mask, width, height, true) : nullptr;
		replace(picture, card.Run(Step::Cover, width, height, false, picture, mask, nullptr, { (float)task.crop[0], (float)task.crop[1], (float)task.crop[2], (float)task.crop[3], mask != nullptr ? 1.0f : 0.0f }));
	}
	while (picture != nullptr && std::fabs(task.width) < width * 0.55f && std::fabs(task.height) < height * 0.55f && width > 8 && height > 8)
	{
		width /= 2;
		height /= 2;
		replace(picture, card.Run(Step::Half, width, height, false, picture, nullptr, nullptr, {}));
	}

	Surface* below = nullptr;
	if (task.coversCanvas == false)
	{
		below = picture != nullptr ? card.Load(canvas.data(), canvasWidth, canvasHeight, false) : nullptr;
		if (below == nullptr)
			return false;
	}

	float angle = -task.rotation * 3.14159265f / 180.0f;
	Surface* result = card.Run(Step::Paint, canvasWidth, canvasHeight, false, picture, below, nullptr, { (float)width, (float)height, task.opacity, (float)task.blendMode, task.centerX, task.centerY, width / task.width, height / task.height, std::cos(angle), std::sin(angle), 0.0f, 0.0f, 0.0f, task.coversCanvas ? 1.0f : 0.0f });
	if (result == nullptr)
		return false;


	/* Back to the memory of the computer, where the texts are written onto it. */
	if (card.reading == nullptr || card.readingWidth != canvasWidth || card.readingHeight != canvasHeight)
	{
		Release(card.reading);
		D3D11_TEXTURE2D_DESC description = {};
		description.Width = (UINT)canvasWidth;
		description.Height = (UINT)canvasHeight;
		description.MipLevels = 1;
		description.ArraySize = 1;
		description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		description.SampleDesc.Count = 1;
		description.Usage = D3D11_USAGE_STAGING;
		description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(card.device->CreateTexture2D(&description, nullptr, &card.reading)))
			return false;
		card.readingWidth = canvasWidth;
		card.readingHeight = canvasHeight;
	}
	card.context->CopyResource(card.reading, result->texture);
	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(card.context->Map(card.reading, 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	for (int y = 0; y < canvasHeight; y++)
		std::memcpy(canvas.data() + (size_t)y * canvasWidth * 4, (const BYTE*)mapped.pData + (size_t)y * mapped.RowPitch, (size_t)canvasWidth * 4);
	card.context->Unmap(card.reading, 0);
	return true;
}




namespace QuickCut
{
	enum class CardState
	{
		Unknown,
		Testing,
		Ready,
		Missing,
		Different, // It draws something else.
		Slow,
	};

	static std::atomic<int> cardState{ (int)CardState::Unknown };
	static std::atomic<bool> isCardWanted{ true };
	static std::atomic<bool> isDisabledForRun{ false };
	static GraphicsCard* sharedCard = nullptr; // Lives as long as the program: a driver may still be busy with it when the program ends.

	static double GetMilliseconds()
	{
		LARGE_INTEGER now = {};
		LARGE_INTEGER frequency = {};
		QueryPerformanceCounter(&now);
		QueryPerformanceFrequency(&frequency);
		return now.QuadPart * 1000.0 / frequency.QuadPart;
	}

	/* The same clip on both, with a little of everything. */
	static CardState TestCard(GraphicsCard& card)
	{
		const int width = 1280;
		const int height = 720;
		std::vector<BYTE> source((size_t)width * height * 4);
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				BYTE* pixel = &source[((size_t)y * width + x) * 4];
				pixel[0] = (BYTE)(x * 255 / width);
				pixel[1] = (BYTE)(y * 255 / height);
				pixel[2] = (BYTE)((x / 40 + y / 40) % 2 * 160 + 40);
				pixel[3] = 255;
			}
		}
		ClipSettings settings;
		settings.isAdjusted = true;
		settings.Set(ClipProperty::Contrast, 0.0, 25.0f);
		settings.Set(ClipProperty::Saturation, 0.0, 20.0f);
		settings.Set(ClipProperty::Sharpness, 0.0, 30.0f);
		settings.Set(ClipProperty::Vignette, 0.0, 30.0f);
		settings.Set(ClipProperty::ScaleX, 0.0, 80.0f);
		settings.Set(ClipProperty::ScaleY, 0.0, 80.0f);
		settings.Set(ClipProperty::Rotation, 0.0, 12.0f);

		std::vector<BYTE> pictures[2];
		double times[2] = {};
		for (int i = 0; i < 2; i++)
		{
			ClipRenderer renderer;
			renderer.card = i == 1 ? &card : nullptr;
			for (int round = 0; round < 6; round++)
			{
				pictures[i].assign(source.size(), 64);
				double start = GetMilliseconds();
				renderer.Render(settings, 0.0, 0.0, 1.0, width, height, source, width, height, pictures[i]);
				if (round > 0)
					times[i] += GetMilliseconds() - start;
			}
			if (i == 1 && renderer.card == nullptr)
				return CardState::Missing;
		}

		long long sum = 0;
		for (size_t i = 0; i < source.size(); i++)
			sum += i % 4 == 3 ? 0 : std::abs(pictures[0][i] - pictures[1][i]);
		if (sum / (source.size() * 0.75) > 1.5)
			return CardState::Different;
		return times[1] < times[0] ? CardState::Ready : CardState::Slow;
	}
}

QuickCut::GraphicsCard* QuickCut::GraphicsCard::Get()
{
	return isCardWanted && cardState == (int)CardState::Ready ? sharedCard : nullptr;
}

int QuickCut::GraphicsCard::GetUse()
{
	if (isDisabledForRun.load())
		return 0;
	return std::max(0, std::min(2, Settings::GetNumber(L"DrawOnCard", 1)));
}

void QuickCut::GraphicsCard::SetUse(int use)
{
	isDisabledForRun.store(false);
	Settings::SetNumber(L"DrawOnCard", use);
	Prepare();
}

void QuickCut::GraphicsCard::SetDisabledForRun(bool disabled)
{
	isDisabledForRun.store(disabled);
}

bool QuickCut::GraphicsCard::IsReadyForExport()
{
	if (GetUse() != 1)
		return false;

	Prepare();
	for (int i = 0; i < 300 && cardState == (int)CardState::Testing; i++)
		Sleep(50);
	return Get() != nullptr;
}

/* Opening a device takes a moment, so it's kept for the next export. */
std::shared_ptr<QuickCut::GraphicsCard> QuickCut::GraphicsCard::GetForExport()
{
	if (GetUse() != 1)
		return nullptr;

	Prepare();
	for (int i = 0; i < 300 && cardState == (int)CardState::Testing; i++)
		Sleep(50);
	if (Get() == nullptr)
		return nullptr;

	static std::mutex mutex;
	static std::weak_ptr<GraphicsCard> used;
	static GraphicsCard* kept = nullptr;
	std::lock_guard<std::mutex> lock(mutex);
	if (used.expired() == false)
		return nullptr;
	if (kept == nullptr)
	{
		kept = new GraphicsCard();
		if (kept->Open() == false)
		{
			delete kept;
			kept = nullptr;
			return nullptr;
		}
	}
	std::shared_ptr<GraphicsCard> card(kept, [](GraphicsCard*) {});
	used = card;
	return card;
}

void QuickCut::GraphicsCard::Prepare()
{
	isCardWanted = GetUse() != 0;
	int expected = (int)CardState::Unknown;
	if (isCardWanted == false || cardState.compare_exchange_strong(expected, (int)CardState::Testing) == false)
		return;

	std::thread([]()
	{
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
		GraphicsCard* card = new GraphicsCard();
		CardState state = card->Open() ? TestCard(*card) : CardState::Missing;
		if (state == CardState::Ready)
			sharedCard = card;
		else
			delete card;
		cardState = (int)state;
	}).detach();
}

void QuickCut::GraphicsCard::GiveUp()
{
	int expected = (int)CardState::Ready;
	cardState.compare_exchange_strong(expected, (int)CardState::Missing);
}

std::wstring QuickCut::GraphicsCard::GetState()
{
	if (GetUse() == 0)
		return Tr(L"The processor draws everything.");

	switch ((CardState)cardState.load())
	{
		case CardState::Ready: return Tr(L"It draws the clips. What it can't do is done by the processor.");
		case CardState::Missing: return Tr(L"This graphics card can't do it, so the processor draws everything.");
		case CardState::Different: return Tr(L"This graphics card draws clips differently from the processor, so the processor does it.");
		case CardState::Slow: return Tr(L"The processor of this computer is faster, so it draws everything.");
		default: return Tr(L"The graphics card is being tested.");
	}
}
