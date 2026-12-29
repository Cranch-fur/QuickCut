#include "UpscaleCard.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include "Fsr/ffx_api.h"
#include "Fsr/ffx_api_dx12.h"
#include "Fsr/ffx_framegeneration.h"
#include "Fsr/ffx_upscale.h"
#include "ClipRenderer.h"
#include "Language.h"
#include "Downloads.h"
#include "UpscaleLibraries.h"






namespace QuickCut
{
	using Microsoft::WRL::ComPtr;

	/* Everything that uses the card takes turns, a command list per picture is enough work for it. */
	static std::recursive_mutex cardMutex;




	/* The parts of XeSS that are used here, as they're described in Intel's developer guide. */
	namespace Xess
	{
		struct Size
		{
			uint32_t x = 0;
			uint32_t y = 0;
		};

		struct Version
		{
			uint16_t major = 0;
			uint16_t minor = 0;
			uint16_t patch = 0;
			uint16_t reserved = 0;
		};

		struct InitParams
		{
			Size output;
			int quality = 0;
			uint32_t flags = 0;
			uint32_t creationNodeMask = 0;
			uint32_t visibleNodeMask = 0;
			ID3D12Heap* bufferHeap = nullptr;
			uint64_t bufferHeapOffset = 0;
			ID3D12Heap* textureHeap = nullptr;
			uint64_t textureHeapOffset = 0;
			void* pipelineLibrary = nullptr;
		};

		struct ExecuteParams
		{
			ID3D12Resource* color = nullptr;
			ID3D12Resource* velocity = nullptr;
			ID3D12Resource* depth = nullptr;
			ID3D12Resource* exposure = nullptr;
			ID3D12Resource* responsiveMask = nullptr;
			ID3D12Resource* output = nullptr;
			float jitterX = 0.0f;
			float jitterY = 0.0f;
			float exposureScale = 1.0f;
			uint32_t resetHistory = 0;
			uint32_t inputWidth = 0;
			uint32_t inputHeight = 0;
			Size bases[6];
			ID3D12DescriptorHeap* descriptorHeap = nullptr;
			uint32_t descriptorHeapOffset = 0;
		};

		static constexpr uint32_t flagResponsiveMask = 1 << 3;
		static constexpr uint32_t flagLdrColor = 1 << 6;

		using GetVersionFunction = int(__cdecl*)(Version*);
		using CreateFunction = int(__cdecl*)(ID3D12Device*, void**);
		using InitFunction = int(__cdecl*)(void*, const InitParams*);
		using ExecuteFunction = int(__cdecl*)(void*, ID3D12GraphicsCommandList*, const ExecuteParams*);
		using DestroyFunction = int(__cdecl*)(void*);
	}




	/*
		The parts of NVIDIA's NGX that are used here. The core of it belongs to the driver, it loads the library with the network itself.
		The order of the functions is the one Visual C++ gives overloaded functions: backwards. It's written down here, so every compiler does the same.
	*/
	namespace Ngx
	{
		struct Parameters
		{
			virtual void __cdecl SetPointer(const char* name, void* value) = 0;
			virtual void __cdecl SetResource12(const char* name, ID3D12Resource* value) = 0;
			virtual void __cdecl SetResource11(const char* name, ID3D11Resource* value) = 0;
			virtual void __cdecl SetInt(const char* name, int value) = 0;
			virtual void __cdecl SetUnsigned(const char* name, unsigned int value) = 0;
			virtual void __cdecl SetDouble(const char* name, double value) = 0;
			virtual void __cdecl SetFloat(const char* name, float value) = 0;
			virtual void __cdecl SetLong(const char* name, unsigned long long value) = 0;
			virtual int __cdecl GetPointer(const char* name, void** value) const = 0;
			virtual int __cdecl GetResource12(const char* name, ID3D12Resource** value) const = 0;
			virtual int __cdecl GetResource11(const char* name, ID3D11Resource** value) const = 0;
			virtual int __cdecl GetInt(const char* name, int* value) const = 0;
			virtual int __cdecl GetUnsigned(const char* name, unsigned int* value) const = 0;
			virtual int __cdecl GetDouble(const char* name, double* value) const = 0;
			virtual int __cdecl GetFloat(const char* name, float* value) const = 0;
			virtual int __cdecl GetLong(const char* name, unsigned long long* value) const = 0;
			virtual void __cdecl Reset() = 0;
		};

		struct CommonInfo
		{
			const wchar_t* const* paths = nullptr;
			unsigned int pathCount = 0;
			void* internalData = nullptr;
			void* logCallback = nullptr;
			int logLevel = 0;
			bool areOtherLogsDisabled = false;
		};

		static constexpr int success = 1;
		static constexpr int version = 0x15;
		static constexpr int featureSuperSampling = 1;
		static constexpr int flagLowResolutionMotion = 1 << 1;

		using InitFunction = int(__cdecl*)(const char* project, int engine, const char* engineVersion, const wchar_t* dataPath, ID3D12Device*, int version, const CommonInfo*);
		using ParametersFunction = int(__cdecl*)(Parameters**);
		using DestroyFunction = int(__cdecl*)(Parameters*);
		using CreateFunction = int(__cdecl*)(ID3D12GraphicsCommandList*, int feature, Parameters*, void** handle);
		using EvaluateFunction = int(__cdecl*)(ID3D12GraphicsCommandList*, const void* handle, const Parameters*, void* callback);
		using ReleaseFunction = int(__cdecl*)(void* handle);
	}




	/* The card with everything that was found out about it. */
	struct Card
	{
		bool isOpened = false;
		std::wstring name;
		UINT vendor = 0;
		LUID luid = {};
		ComPtr<IDXGIAdapter1> adapter;
		ComPtr<ID3D12Device> device;
		ComPtr<ID3D12CommandQueue> queue;

		/* AMD's versions with their numbers, for example "3.1.6". */
		PfnFfxCreateContext createContext = nullptr;
		PfnFfxDestroyContext destroyContext = nullptr;
		PfnFfxQuery query = nullptr;
		PfnFfxDispatch dispatch = nullptr;
		PfnFfxConfigure configure = nullptr;
		std::vector<std::pair<uint64_t, std::string>> upscalers;
		std::vector<std::pair<uint64_t, std::string>> generators;

		HMODULE xess = nullptr;

		bool isNgxTried = false;
		HMODULE ngx = nullptr;
		Ngx::Parameters* ngxParameters = nullptr;
		std::wstring ngxProblem;
	};

	static Card& GetCard()
	{
		static Card& card = *new Card(); // It's never closed, because nobody knows what the drivers still do when the program ends.
		return card;
	}

	static constexpr UINT vendorNvidia = 0x10DE;
	static constexpr UINT vendorIntel = 0x8086;

	static void OpenCard(Card& card)
	{
		if (card.isOpened)
			return;

		card.isOpened = true;

		/* Older versions of Windows don't have these files. */
		HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
		HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
		using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
		CreateFactory createFactory = dxgi != nullptr ? (CreateFactory)(void*)GetProcAddress(dxgi, "CreateDXGIFactory1") : nullptr;
		PFN_D3D12_CREATE_DEVICE createDevice = d3d12 != nullptr ? (PFN_D3D12_CREATE_DEVICE)(void*)GetProcAddress(d3d12, "D3D12CreateDevice") : nullptr;
		ComPtr<IDXGIFactory1> factory;
		if (createFactory == nullptr || FAILED(createFactory(IID_PPV_ARGS(factory.GetAddressOf()))))
			return;

		/* A notebook has two cards, the fast one comes first when Windows can sort them. */
		ComPtr<IDXGIFactory6> sorted;
		factory.As(&sorted);
		for (UINT i = 0; i < 16; i++)
		{
			ComPtr<IDXGIAdapter1> adapter;
			HRESULT result = sorted != nullptr ? sorted->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.GetAddressOf())) : factory->EnumAdapters1(i, adapter.GetAddressOf());
			if (FAILED(result))
				break;

			DXGI_ADAPTER_DESC1 description = {};
			adapter->GetDesc1(&description);
			if ((description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
				continue;

			if (card.adapter == nullptr)
			{
				card.adapter = adapter;
				card.name = description.Description;
				card.vendor = description.VendorId;
				card.luid = description.AdapterLuid;
			}
			ComPtr<ID3D12Device> device;
			if (createDevice == nullptr || FAILED(createDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf()))))
				continue;

			D3D12_COMMAND_QUEUE_DESC queue = {};
			queue.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
			if (FAILED(device->CreateCommandQueue(&queue, IID_PPV_ARGS(card.queue.ReleaseAndGetAddressOf()))))
				continue;

			card.device = device;
			card.adapter = adapter;
			card.name = description.Description;
			card.vendor = description.VendorId;
			card.luid = description.AdapterLuid;
			break;
		}
	}

	static std::vector<std::pair<uint64_t, std::string>> GetFsrVersions(Card& card, uint64_t type)
	{
		std::vector<std::pair<uint64_t, std::string>> versions;
		uint64_t count = 0;
		ffxQueryDescGetVersions question = {};
		question.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
		question.createDescType = type;
		question.device = card.device.Get();
		question.outputCount = &count;
		if (card.query(nullptr, &question.header) != FFX_API_RETURN_OK || count == 0 || count > 64)
			return versions;

		std::vector<uint64_t> numbers((size_t)count);
		std::vector<const char*> names((size_t)count);
		question.versionIds = numbers.data();
		question.versionNames = names.data();
		if (card.query(nullptr, &question.header) != FFX_API_RETURN_OK)
			return versions;
		for (size_t i = 0; i < count; i++)
			versions.emplace_back(numbers[i], names[i] != nullptr ? names[i] : "");
		return versions;
	}

	static void OpenFsr(Card& card, bool isForFrames)
	{
		std::vector<std::pair<uint64_t, std::string>>& versions = isForFrames ? card.generators : card.upscalers;
		UpscaleLibrary library = isForFrames ? UpscaleLibrary::FsrFrames : UpscaleLibrary::Fsr;
		if (versions.empty() == false || card.device == nullptr || UpscaleLibraries::IsThere(library) == false)
			return;

		HMODULE module = UpscaleLibraries::Load(library);
		if (module == nullptr)
			return;

		card.createContext = (PfnFfxCreateContext)(void*)GetProcAddress(module, "ffxCreateContext");
		card.destroyContext = (PfnFfxDestroyContext)(void*)GetProcAddress(module, "ffxDestroyContext");
		card.query = (PfnFfxQuery)(void*)GetProcAddress(module, "ffxQuery");
		card.dispatch = (PfnFfxDispatch)(void*)GetProcAddress(module, "ffxDispatch");
		card.configure = (PfnFfxConfigure)(void*)GetProcAddress(module, "ffxConfigure");
		if (card.createContext == nullptr || card.destroyContext == nullptr || card.query == nullptr || card.dispatch == nullptr || card.configure == nullptr)
			return;

		versions = GetFsrVersions(card, isForFrames ? FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION : FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE);
	}

	/* The newest version with this first number. Null when the card can't use it. */
	static const std::pair<uint64_t, std::string>* FindFsrVersion(const std::vector<std::pair<uint64_t, std::string>>& versions, char number)
	{
		const std::pair<uint64_t, std::string>* found = nullptr;
		for (const std::pair<uint64_t, std::string>& version : versions)
		{
			if (version.second.empty() == false && version.second[0] == number && (found == nullptr || version.second > found->second))
				found = &version;
		}
		return found;
	}

	/* The folder of the driver with the core of NGX is written down in the registry. */
	static std::wstring FindNgxCore()
	{
		static const wchar_t* const places[2][2] = { { L"SYSTEM\\CurrentControlSet\\Services\\nvlddmkm\\NGXCore", L"NGXPath" }, { L"SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", L"FullPath" } };
		for (const auto& place : places)
		{
			wchar_t folder[MAX_PATH] = {};
			DWORD size = sizeof(folder) - sizeof(wchar_t);
			if (RegGetValueW(HKEY_LOCAL_MACHINE, place[0], place[1], RRF_RT_REG_SZ, nullptr, folder, &size) != ERROR_SUCCESS)
				continue;
			for (const wchar_t* name : { L"\\_nvngx.dll", L"\\nvngx.dll" })
			{
				std::wstring path = std::wstring(folder) + name;
				if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
					return path;
			}
		}
		return L"";
	}

	static void OpenNgx(Card& card)
	{
		if (card.isNgxTried || card.device == nullptr || UpscaleLibraries::IsThere(UpscaleLibrary::Dlss) == false)
			return;

		card.isNgxTried = true;
		card.ngxProblem = Tr(L"The driver doesn't offer DLSS. A newer one may help.");
		std::wstring path = FindNgxCore();
		if (path.empty() || UpscaleLibraries::Load(UpscaleLibrary::Dlss) == nullptr)
			return;

		card.ngx = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (card.ngx == nullptr)
			return;

		Ngx::InitFunction init = (Ngx::InitFunction)(void*)GetProcAddress(card.ngx, "NVSDK_NGX_D3D12_Init_ProjectID");
		Ngx::ParametersFunction getParameters = (Ngx::ParametersFunction)(void*)GetProcAddress(card.ngx, "NVSDK_NGX_D3D12_GetCapabilityParameters");
		if (init == nullptr || getParameters == nullptr)
			return;

		std::wstring folder = UpscaleLibraries::GetFolder(UpscaleLibrary::Dlss);
		std::wstring searched = folder.substr(0, folder.size() - 1);
		std::wstring written = GetToolFolder(L"Upscalers"); // The folder of the program may be protected.
		const wchar_t* paths[1] = { searched.c_str() };
		Ngx::CommonInfo info;
		info.paths = paths;
		info.pathCount = 1;
		int result = init("6b1f2a54-3c0e-4d8e-9d0b-51c7e2a9f3d7", 0, "1.0", written.c_str(), card.device.Get(), Ngx::version, &info);
		if (result != Ngx::success)
			return;

		Ngx::Parameters* parameters = nullptr;
		if (getParameters(&parameters) != Ngx::success || parameters == nullptr)
			return;

		int isAvailable = 0;
		int needsDriver = 0;
		parameters->GetInt("SuperSampling.Available", &isAvailable);
		parameters->GetInt("SuperSampling.NeedsUpdatedDriver", &needsDriver);
		if (isAvailable == 0)
		{
			card.ngxProblem = needsDriver != 0 ? Tr(L"DLSS needs a newer driver.") : Tr(L"DLSS needs a GeForce RTX card.");
			return;
		}
		card.ngxParameters = parameters;
		card.ngxProblem.clear();
	}




	static unsigned short ToHalf(float value)
	{
		unsigned int bits = 0;
		std::memcpy(&bits, &value, 4);
		unsigned int sign = (bits >> 16) & 0x8000u;
		int exponent = (int)((bits >> 23) & 0xFFu) - 112;
		if (exponent <= 0)
			return (unsigned short)sign;
		if (exponent >= 31)
			return (unsigned short)(sign | 0x7BFFu);
		return (unsigned short)(sign | ((unsigned int)exponent << 10) | ((bits >> 13) & 0x3FFu));
	}

	/* The textures and the commands every one of them needs. The upscaler itself is started by the class that's made from it. */
	class Session12 : public CardSession
	{
	private:
		struct Input
		{
			ComPtr<ID3D12Resource> texture;
			ComPtr<ID3D12Resource> upload;
			D3D12_PLACED_SUBRESOURCE_FOOTPRINT place = {};
			BYTE* memory = nullptr;
		};

		ComPtr<ID3D12CommandAllocator> allocator;
		ComPtr<ID3D12Fence> fence;
		HANDLE event = nullptr;
		UINT64 fenceValue = 0;
		ComPtr<ID3D12Resource> reading;
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT readingPlace = {};


	protected:
		Card& card;
		int sourceWidth = 0;
		int sourceHeight = 0;
		int width = 0;
		int height = 0;
		ComPtr<ID3D12GraphicsCommandList> list;
		Input color;
		Input motion;
		Input depth;
		Input mask;
		ComPtr<ID3D12Resource> output;

		bool CreateBuffer(D3D12_HEAP_TYPE type, UINT64 size, ComPtr<ID3D12Resource>& buffer)
		{
			D3D12_HEAP_PROPERTIES heap = {};
			heap.Type = type;
			D3D12_RESOURCE_DESC description = {};
			description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			description.Width = size;
			description.Height = 1;
			description.DepthOrArraySize = 1;
			description.MipLevels = 1;
			description.SampleDesc.Count = 1;
			description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			return SUCCEEDED(card.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description, type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(buffer.ReleaseAndGetAddressOf())));
		}

		bool CreateTexture(int textureWidth, int textureHeight, DXGI_FORMAT format, bool isOutput, ComPtr<ID3D12Resource>& texture)
		{
			D3D12_HEAP_PROPERTIES heap = {};
			heap.Type = D3D12_HEAP_TYPE_DEFAULT;
			D3D12_RESOURCE_DESC description = {};
			description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			description.Width = (UINT64)textureWidth;
			description.Height = (UINT)textureHeight;
			description.DepthOrArraySize = 1;
			description.MipLevels = 1;
			description.Format = format;
			description.SampleDesc.Count = 1;
			description.Flags = isOutput ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
			return SUCCEEDED(card.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description, isOutput ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(texture.ReleaseAndGetAddressOf())));
		}

		bool CreateInput(int inputWidth, int inputHeight, DXGI_FORMAT format, Input& input)
		{
			if (CreateTexture(inputWidth, inputHeight, format, false, input.texture) == false)
				return false;

			D3D12_RESOURCE_DESC description = input.texture->GetDesc();
			UINT64 size = 0;
			card.device->GetCopyableFootprints(&description, 0, 1, 0, &input.place, nullptr, nullptr, &size);
			D3D12_RANGE nothing = { 0, 0 };
			return CreateBuffer(D3D12_HEAP_TYPE_UPLOAD, size, input.upload) && SUCCEEDED(input.upload->Map(0, &nothing, (void**)&input.memory));
		}

		static void AddBarrier(ID3D12GraphicsCommandList* commands, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
		{
			D3D12_RESOURCE_BARRIER barrier = {};
			barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
			barrier.Transition.pResource = resource;
			barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
			barrier.Transition.StateBefore = from;
			barrier.Transition.StateAfter = to;
			commands->ResourceBarrier(1, &barrier);
		}

		void Upload(Input& input)
		{
			AddBarrier(list.Get(), input.texture.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
			D3D12_TEXTURE_COPY_LOCATION from = {};
			from.pResource = input.upload.Get();
			from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
			from.PlacedFootprint = input.place;
			D3D12_TEXTURE_COPY_LOCATION to = {};
			to.pResource = input.texture.Get();
			to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
			AddBarrier(list.Get(), input.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		}

		bool BeginList()
		{
			return SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr));
		}

		/* Sends the commands and waits for the end of them. A card that hangs is given up after a minute. */
		bool FinishList()
		{
			if (FAILED(list->Close()))
				return false;

			ID3D12CommandList* lists[1] = { list.Get() };
			card.queue->ExecuteCommandLists(1, lists);
			fenceValue++;
			if (FAILED(card.queue->Signal(fence.Get(), fenceValue)))
				return false;
			if (fence->GetCompletedValue() < fenceValue)
			{
				if (FAILED(fence->SetEventOnCompletion(fenceValue, event)) || WaitForSingleObject(event, 60000) != WAIT_OBJECT_0)
					return false;
			}
			return SUCCEEDED(card.device->GetDeviceRemovedReason());
		}

		/* Adds the upscaler to the commands. */
		virtual bool Record(bool isReset, float milliseconds) = 0;


	public:
		Session12(Card& card, int sourceWidth, int sourceHeight, int width, int height) : card(card), sourceWidth(sourceWidth), sourceHeight(sourceHeight), width(width), height(height)
		{
		}

		~Session12() override
		{
			if (event != nullptr)
				CloseHandle(event);
		}

		bool Create()
		{
			event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
			if (event == nullptr || FAILED(card.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf()))) || FAILED(card.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(list.GetAddressOf()))) || FAILED(card.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf()))))
				return false;

			list->Close();
			if (CreateInput(sourceWidth, sourceHeight, DXGI_FORMAT_R8G8B8A8_UNORM, color) == false || CreateInput(sourceWidth, sourceHeight, DXGI_FORMAT_R16G16_FLOAT, motion) == false || CreateInput(sourceWidth, sourceHeight, DXGI_FORMAT_R32_FLOAT, depth) == false || CreateInput(sourceWidth, sourceHeight, DXGI_FORMAT_R8_UNORM, mask) == false || CreateTexture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, true, output) == false)
				return false;

			D3D12_RESOURCE_DESC description = output->GetDesc();
			UINT64 size = 0;
			card.device->GetCopyableFootprints(&description, 0, 1, 0, &readingPlace, nullptr, nullptr, &size);
			if (CreateBuffer(D3D12_HEAP_TYPE_READBACK, size, reading) == false)
				return false;

			/* Everything is equally far away, all the time. */
			for (int y = 0; y < sourceHeight; y++)
			{
				float* row = (float*)(depth.memory + (size_t)y * depth.place.Footprint.RowPitch);
				std::fill(row, row + sourceWidth, 0.5f);
			}
			return Prepare() && BeginList() && (Upload(depth), true) && FinishList();
		}

		/* What has to be made before the first picture. */
		virtual bool Prepare() = 0;

		bool Run(const std::vector<BYTE>& pixels, const MotionField& field, bool isReset, float milliseconds, std::vector<BYTE>& result) override
		{
			std::lock_guard<std::recursive_mutex> lock(cardMutex);
			if (pixels.size() < (size_t)sourceWidth * sourceHeight * 4 || BeginList() == false)
				return false;

			const int size = MotionField::blockSize;
			bool hasMotion = field.columns == (sourceWidth + size - 1) / size && field.rows == (sourceHeight + size - 1) / size;
			for (int y = 0; y < sourceHeight; y++)
			{
				const BYTE* from = &pixels[(size_t)y * sourceWidth * 4];
				BYTE* to = color.memory + (size_t)y * color.place.Footprint.RowPitch;
				unsigned short* moves = (unsigned short*)(motion.memory + (size_t)y * motion.place.Footprint.RowPitch);
				BYTE* doubts = mask.memory + (size_t)y * mask.place.Footprint.RowPitch;
				for (int x = 0; x < sourceWidth; x++, from += 4, to += 4)
				{
					to[0] = from[2];
					to[1] = from[1];
					to[2] = from[0];
					to[3] = 255;
				}
				for (int column = 0; column * size < sourceWidth; column++)
				{
					size_t index = (size_t)(y / size) * std::max(1, field.columns) + column;
					unsigned short moveX = hasMotion ? ToHalf(field.x[index]) : 0;
					unsigned short moveY = hasMotion ? ToHalf(field.y[index]) : 0;
					BYTE doubt = hasMotion ? (BYTE)(field.uncertainty[index] * 230.0f) : 0;
					for (int x = column * size; x < std::min(sourceWidth, (column + 1) * size); x++)
					{
						moves[x * 2] = moveX;
						moves[x * 2 + 1] = moveY;
						doubts[x] = doubt;
					}
				}
			}
			Upload(color);
			Upload(motion);
			Upload(mask);
			if (Record(isReset, milliseconds) == false)
			{
				list->Close();
				return false;
			}

			AddBarrier(list.Get(), output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
			D3D12_TEXTURE_COPY_LOCATION from = {};
			from.pResource = output.Get();
			from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			D3D12_TEXTURE_COPY_LOCATION to = {};
			to.pResource = reading.Get();
			to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
			to.PlacedFootprint = readingPlace;
			list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
			AddBarrier(list.Get(), output.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
			if (FinishList() == false)
				return false;

			BYTE* memory = nullptr;
			if (FAILED(reading->Map(0, nullptr, (void**)&memory)))
				return false;
			result.resize((size_t)width * height * 4);
			for (int y = 0; y < height; y++)
			{
				const BYTE* row = memory + (size_t)y * readingPlace.Footprint.RowPitch;
				BYTE* target = &result[(size_t)y * width * 4];
				for (int x = 0; x < width; x++, row += 4, target += 4)
				{
					target[0] = row[2];
					target[1] = row[1];
					target[2] = row[0];
					target[3] = 255;
				}
			}
			D3D12_RANGE nothing = { 0, 0 };
			reading->Unmap(0, &nothing);
			return true;
		}
	};




	static FfxApiResource DescribeResource(ID3D12Resource* resource, uint32_t state, uint32_t usage)
	{
		D3D12_RESOURCE_DESC description = resource->GetDesc();
		FfxApiResource result = {};
		result.resource = resource;
		result.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
		result.description.format = ffxApiGetSurfaceFormatDX12(description.Format);
		result.description.width = (uint32_t)description.Width;
		result.description.height = description.Height;
		result.description.depth = 1;
		result.description.mipCount = 1;
		result.description.usage = usage;
		result.state = state;
		return result;
	}

	class FsrSession : public Session12
	{
	private:
		uint64_t version = 0;
		float sharpness = 0.0f;
		ffxContext context = nullptr;


	public:
		FsrSession(Card& card, uint64_t version, int sourceWidth, int sourceHeight, int width, int height, float sharpness) : Session12(card, sourceWidth, sourceHeight, width, height), version(version), sharpness(sharpness)
		{
		}

		~FsrSession() override
		{
			std::lock_guard<std::recursive_mutex> lock(cardMutex);
			if (context != nullptr)
				card.destroyContext(&context, nullptr);
		}

		bool Prepare() override
		{
			ffxOverrideVersion wanted = {};
			wanted.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
			wanted.versionId = version;
			ffxCreateContextDescUpscaleVersion made = {};
			made.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
			made.header.pNext = &wanted.header;
			made.version = FFX_UPSCALER_VERSION;
			ffxCreateBackendDX12Desc backend = {};
			backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
			backend.header.pNext = &made.header;
			backend.device = card.device.Get();
			ffxCreateContextDescUpscale description = {};
			description.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
			description.header.pNext = &backend.header;
			description.flags = FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
			description.maxRenderSize = { (uint32_t)sourceWidth, (uint32_t)sourceHeight };
			description.maxUpscaleSize = { (uint32_t)width, (uint32_t)height };
			return card.createContext(&context, &description.header, nullptr) == FFX_API_RETURN_OK;
		}

		bool Record(bool isReset, float milliseconds) override
		{
			ffxDispatchDescUpscale task = {};
			task.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
			task.commandList = list.Get();
			task.color = DescribeResource(color.texture.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
			task.depth = DescribeResource(depth.texture.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
			task.motionVectors = DescribeResource(motion.texture.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
			task.reactive = DescribeResource(mask.texture.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
			task.output = DescribeResource(output.Get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, FFX_API_RESOURCE_USAGE_UAV);
			task.motionVectorScale = { 1.0f, 1.0f };
			task.renderSize = { (uint32_t)sourceWidth, (uint32_t)sourceHeight };
			task.upscaleSize = { (uint32_t)width, (uint32_t)height };
			task.enableSharpening = sharpness > 0.01f;
			task.sharpness = sharpness;
			task.frameTimeDelta = milliseconds;
			task.preExposure = 1.0f;
			task.reset = isReset;
			task.cameraNear = 0.1f;
			task.cameraFar = 100.0f;
			task.cameraFovAngleVertical = 1.0f;
			task.viewSpaceToMetersFactor = 1.0f;
			task.flags = FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
			return card.dispatch(&context, &task.header) == FFX_API_RETURN_OK;
		}
	};




	class XessSession : public Session12
	{
	private:
		void* context = nullptr;


	public:
		XessSession(Card& card, int sourceWidth, int sourceHeight, int width, int height) : Session12(card, sourceWidth, sourceHeight, width, height)
		{
		}

		~XessSession() override
		{
			std::lock_guard<std::recursive_mutex> lock(cardMutex);
			Xess::DestroyFunction destroy = (Xess::DestroyFunction)(void*)GetProcAddress(card.xess, "xessDestroyContext");
			if (context != nullptr && destroy != nullptr)
				destroy(context);
		}

		bool Prepare() override
		{
			Xess::CreateFunction create = (Xess::CreateFunction)(void*)GetProcAddress(card.xess, "xessD3D12CreateContext");
			Xess::InitFunction init = (Xess::InitFunction)(void*)GetProcAddress(card.xess, "xessD3D12Init");
			if (create == nullptr || init == nullptr || create(card.device.Get(), &context) < 0)
				return false;

			/* The nearest of Intel's steps, from ultra performance (100) to the same size (106). */
			static const float ratios[7] = { 3.0f, 2.3f, 2.0f, 1.7f, 1.5f, 1.3f, 1.0f };
			float ratio = (float)width / sourceWidth;
			int nearest = 0;
			for (int i = 1; i < 7; i++)
			{
				if (std::fabs(ratios[i] - ratio) < std::fabs(ratios[nearest] - ratio))
					nearest = i;
			}
			Xess::InitParams params;
			params.output = { (uint32_t)width, (uint32_t)height };
			params.quality = 100 + nearest;
			params.flags = Xess::flagLdrColor | Xess::flagResponsiveMask;
			return init(context, &params) >= 0;
		}

		bool Record(bool isReset, float) override
		{
			Xess::ExecuteFunction execute = (Xess::ExecuteFunction)(void*)GetProcAddress(card.xess, "xessD3D12Execute");
			Xess::ExecuteParams params;
			params.color = color.texture.Get();
			params.velocity = motion.texture.Get();
			params.depth = depth.texture.Get();
			params.responsiveMask = mask.texture.Get();
			params.output = output.Get();
			params.resetHistory = isReset ? 1 : 0;
			params.inputWidth = (uint32_t)sourceWidth;
			params.inputHeight = (uint32_t)sourceHeight;
			return execute != nullptr && execute(context, list.Get(), &params) >= 0;
		}
	};




	class DlssSession : public Session12
	{
	private:
		int model = 0;
		void* handle = nullptr;


	public:
		DlssSession(Card& card, int sourceWidth, int sourceHeight, int width, int height, int model) : Session12(card, sourceWidth, sourceHeight, width, height), model(model)
		{
		}

		~DlssSession() override
		{
			std::lock_guard<std::recursive_mutex> lock(cardMutex);
			Ngx::ReleaseFunction release = (Ngx::ReleaseFunction)(void*)GetProcAddress(card.ngx, "NVSDK_NGX_D3D12_ReleaseFeature");
			if (handle != nullptr && release != nullptr)
				release(handle);
		}

		bool Prepare() override
		{
			Ngx::CreateFunction create = (Ngx::CreateFunction)(void*)GetProcAddress(card.ngx, "NVSDK_NGX_D3D12_CreateFeature");
			if (create == nullptr || BeginList() == false)
				return false;

			/* The numbers of the steps are those of NVIDIA: performance, balanced, quality, ultra performance, ultra quality, the same size. */
			float ratio = (float)width / sourceWidth;
			int quality = ratio < 1.1f ? 5 : ratio < 1.6f ? 2 : ratio < 1.85f ? 1 : ratio < 2.5f ? 0 : 3;
			Ngx::Parameters& parameters = *card.ngxParameters;
			parameters.SetUnsigned("CreationNodeMask", 1);
			parameters.SetUnsigned("VisibilityNodeMask", 1);
			parameters.SetUnsigned("Width", (unsigned int)sourceWidth);
			parameters.SetUnsigned("Height", (unsigned int)sourceHeight);
			parameters.SetUnsigned("OutWidth", (unsigned int)width);
			parameters.SetUnsigned("OutHeight", (unsigned int)height);
			parameters.SetInt("PerfQualityValue", quality);
			parameters.SetInt("DLSS.Feature.Create.Flags", Ngx::flagLowResolutionMotion);
			parameters.SetInt("DLSS.Enable.Output.Subrects", 0);
			for (const char* name : { "DLAA", "Quality", "Balanced", "Performance", "UltraPerformance", "UltraQuality" })
				parameters.SetUnsigned((std::string("DLSS.Hint.Render.Preset.") + name).c_str(), (unsigned int)model);
			bool isCreated = create(list.Get(), Ngx::featureSuperSampling, &parameters, &handle) == Ngx::success && handle != nullptr;
			return FinishList() && isCreated;
		}

		bool Record(bool isReset, float milliseconds) override
		{
			Ngx::EvaluateFunction evaluate = (Ngx::EvaluateFunction)(void*)GetProcAddress(card.ngx, "NVSDK_NGX_D3D12_EvaluateFeature");
			if (evaluate == nullptr)
				return false;

			Ngx::Parameters& parameters = *card.ngxParameters;
			parameters.SetResource12("Color", color.texture.Get());
			parameters.SetResource12("Output", output.Get());
			parameters.SetResource12("Depth", depth.texture.Get());
			parameters.SetResource12("MotionVectors", motion.texture.Get());
			parameters.SetResource12("DLSS.Input.Bias.Current.Color.Mask", mask.texture.Get());
			parameters.SetFloat("Jitter.Offset.X", 0.0f);
			parameters.SetFloat("Jitter.Offset.Y", 0.0f);
			parameters.SetFloat("Sharpness", 0.0f);
			parameters.SetInt("Reset", isReset ? 1 : 0);
			parameters.SetFloat("MV.Scale.X", 1.0f);
			parameters.SetFloat("MV.Scale.Y", 1.0f);
			parameters.SetFloat("DLSS.Pre.Exposure", 1.0f);
			parameters.SetFloat("DLSS.Exposure.Scale", 1.0f);
			parameters.SetFloat("FrameTimeDeltaInMsec", milliseconds);
			parameters.SetUnsigned("DLSS.Render.Subrect.Dimensions.Width", (unsigned int)sourceWidth);
			parameters.SetUnsigned("DLSS.Render.Subrect.Dimensions.Height", (unsigned int)sourceHeight);
			return evaluate(list.Get(), handle, &parameters, nullptr) == Ngx::success;
		}
	};




	/* Frame generation: it keeps the last picture itself and returns the one in the middle. */
	class GeneratorSession : public Session12
	{
	private:
		uint64_t version = 0;
		uint64_t number = 0;
		ffxContext context = nullptr;


	public:
		GeneratorSession(Card& card, uint64_t version, int width, int height) : Session12(card, width, height, width, height), version(version)
		{
		}

		~GeneratorSession() override
		{
			std::lock_guard<std::recursive_mutex> lock(cardMutex);
			if (context != nullptr)
				card.destroyContext(&context, nullptr);
		}

		bool Prepare() override
		{
			ffxOverrideVersion wanted = {};
			wanted.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
			wanted.versionId = version;
			ffxCreateContextDescFrameGenerationVersion made = {};
			made.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;
			made.header.pNext = &wanted.header;
			made.version = FFX_FRAMEGENERATION_VERSION;
			ffxCreateBackendDX12Desc backend = {};
			backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
			backend.header.pNext = &made.header;
			backend.device = card.device.Get();
			ffxCreateContextDescFrameGeneration description = {};
			description.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
			description.header.pNext = &backend.header;
			description.displaySize = { (uint32_t)width, (uint32_t)height };
			description.maxRenderSize = { (uint32_t)width, (uint32_t)height };
			description.backBufferFormat = FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
			return card.createContext(&context, &description.header, nullptr) == FFX_API_RETURN_OK;
		}

		bool Record(bool isReset, float milliseconds) override
		{
			number++;
			ffxConfigureDescFrameGeneration settings = {};
			settings.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
			settings.frameGenerationEnabled = true;
			settings.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
			settings.generationRect = { 0, 0, width, height };
			settings.frameID = number;
			if (card.configure(&context, &settings.header) != FFX_API_RETURN_OK)
				return false;

			ffxDispatchDescFrameGenerationPrepareV2 before = {};
			before.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
			before.frameID = number;
			before.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
			before.commandList = list.Get();
			before.renderSize = { (uint32_t)width, (uint32_t)height };
			before.motionVectorScale = { 1.0f, 1.0f };
			before.frameTimeDelta = milliseconds;
			before.reset = isReset;
			before.cameraNear = 0.1f;
			before.cameraFar = 100.0f;
			before.cameraFovAngleVertical = 1.0f;
			before.viewSpaceToMetersFactor = 1.0f;
			before.depth = DescribeResource(depth.texture.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
			before.motionVectors = DescribeResource(motion.texture.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
			before.cameraUp[1] = 1.0f;
			before.cameraRight[0] = 1.0f;
			before.cameraForward[2] = 1.0f;
			if (card.dispatch(&context, &before.header) != FFX_API_RETURN_OK)
				return false;

			ffxDispatchDescFrameGeneration task = {};
			task.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
			task.commandList = list.Get();
			task.presentColor = DescribeResource(color.texture.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, FFX_API_RESOURCE_USAGE_READ_ONLY);
			task.outputs[0] = DescribeResource(output.Get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, FFX_API_RESOURCE_USAGE_UAV);
			task.numGeneratedFrames = 1;
			task.reset = isReset;
			task.backbufferTransferFunction = FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
			task.minMaxLuminance[1] = 300.0f;
			task.generationRect = { 0, 0, width, height };
			task.frameID = number;
			return card.dispatch(&context, &task.header) == FFX_API_RETURN_OK;
		}
	};




	/*
		The upscalers inside of the drivers of NVIDIA (RTX Video Super Resolution) and Intel. They're switched on for the ordinary video scaler of Direct3D 11,
		in the same way as browsers and players do it. Nobody can ask the driver whether it really did it, so the result is compared, see IsSupported.
	*/
	class VideoSession : public CardSession
	{
	private:
		int sourceWidth = 0;
		int sourceHeight = 0;
		int width = 0;
		int height = 0;
		ComPtr<ID3D11Device> device;
		ComPtr<ID3D11DeviceContext> context;
		ComPtr<ID3D11VideoDevice> videoDevice;
		ComPtr<ID3D11VideoContext> videoContext;
		ComPtr<ID3D11VideoProcessorEnumerator> enumerator;
		ComPtr<ID3D11VideoProcessor> processor;
		ComPtr<ID3D11Texture2D> source;
		ComPtr<ID3D11Texture2D> target;
		ComPtr<ID3D11Texture2D> reading;
		ComPtr<ID3D11VideoProcessorInputView> inputView;
		ComPtr<ID3D11VideoProcessorOutputView> outputView;


	public:
		bool Create(Card& card, int fromWidth, int fromHeight, int toWidth, int toHeight, bool isEnhanced)
		{
			sourceWidth = fromWidth;
			sourceHeight = fromHeight;
			width = toWidth;
			height = toHeight;
			HMODULE library = LoadLibraryW(L"d3d11.dll");
			PFN_D3D11_CREATE_DEVICE createDevice = library != nullptr ? (PFN_D3D11_CREATE_DEVICE)(void*)GetProcAddress(library, "D3D11CreateDevice") : nullptr;
			if (createDevice == nullptr || card.adapter == nullptr || FAILED(createDevice(card.adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
				return false;
			if (FAILED(device.As(&videoDevice)) || FAILED(context.As(&videoContext)))
				return false;

			D3D11_VIDEO_PROCESSOR_CONTENT_DESC content = {};
			content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
			content.InputFrameRate = { 30, 1 };
			content.InputWidth = (UINT)sourceWidth;
			content.InputHeight = (UINT)sourceHeight;
			content.OutputFrameRate = { 30, 1 };
			content.OutputWidth = (UINT)width;
			content.OutputHeight = (UINT)height;
			content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
			if (FAILED(videoDevice->CreateVideoProcessorEnumerator(&content, enumerator.GetAddressOf())) || FAILED(videoDevice->CreateVideoProcessor(enumerator.Get(), 0, processor.GetAddressOf())))
				return false;

			D3D11_TEXTURE2D_DESC description = {};
			description.Width = (UINT)sourceWidth;
			description.Height = (UINT)sourceHeight;
			description.MipLevels = 1;
			description.ArraySize = 1;
			description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			description.SampleDesc.Count = 1;
			description.Usage = D3D11_USAGE_DEFAULT;
			description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
			if (FAILED(device->CreateTexture2D(&description, nullptr, source.GetAddressOf())))
				return false;
			description.Width = (UINT)width;
			description.Height = (UINT)height;
			description.BindFlags = D3D11_BIND_RENDER_TARGET;
			if (FAILED(device->CreateTexture2D(&description, nullptr, target.GetAddressOf())))
				return false;
			description.BindFlags = 0;
			description.Usage = D3D11_USAGE_STAGING;
			description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (FAILED(device->CreateTexture2D(&description, nullptr, reading.GetAddressOf())))
				return false;

			D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC input = {};
			input.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
			D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC output = {};
			output.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
			if (FAILED(videoDevice->CreateVideoProcessorInputView(source.Get(), enumerator.Get(), &input, inputView.GetAddressOf())) || FAILED(videoDevice->CreateVideoProcessorOutputView(target.Get(), enumerator.Get(), &output, outputView.GetAddressOf())))
				return false;

			RECT all = { 0, 0, sourceWidth, sourceHeight };
			RECT place = { 0, 0, width, height };
			videoContext->VideoProcessorSetStreamSourceRect(processor.Get(), 0, TRUE, &all);
			videoContext->VideoProcessorSetStreamDestRect(processor.Get(), 0, TRUE, &place);
			videoContext->VideoProcessorSetOutputTargetRect(processor.Get(), TRUE, &place);
			videoContext->VideoProcessorSetStreamFrameFormat(processor.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
			videoContext->VideoProcessorSetStreamAutoProcessingMode(processor.Get(), 0, FALSE);
			return isEnhanced == false || Enhance(card.vendor);
		}

		bool Enhance(UINT vendor)
		{
			if (vendor == vendorNvidia)
			{
				static const GUID nvidia = { 0xd43ce1b3, 0x1f4b, 0x48ac, { 0xba, 0xee, 0xc3, 0xc2, 0x53, 0x75, 0xe6, 0xf7 } };
				UINT values[3] = { 1, 2, 1 }; // Version, method, switched on.
				return SUCCEEDED(videoContext->VideoProcessorSetStreamExtension(processor.Get(), 0, &nvidia, sizeof(values), values));
			}
			if (vendor == vendorIntel)
			{
				struct Extension
				{
					UINT function;
					void* value;
				};

				static const GUID intel = { 0xedd1d4b9, 0x8659, 0x4cbc, { 0xa4, 0xd6, 0x98, 0x31, 0xa2, 0x16, 0x3a, 0xc3 } };
				UINT version = 3;
				UINT mode = 1;
				UINT scaling = 2;
				Extension extension = { 0x01, &version };
				if (FAILED(videoContext->VideoProcessorSetOutputExtension(processor.Get(), &intel, sizeof(extension), &extension)))
					return false;
				extension = { 0x20, &mode };
				if (FAILED(videoContext->VideoProcessorSetOutputExtension(processor.Get(), &intel, sizeof(extension), &extension)))
					return false;
				extension = { 0x37, &scaling };
				return SUCCEEDED(videoContext->VideoProcessorSetStreamExtension(processor.Get(), 0, &intel, sizeof(extension), &extension));
			}
			return false;
		}

		bool Run(const std::vector<BYTE>& pixels, const MotionField&, bool, float, std::vector<BYTE>& result) override
		{
			std::lock_guard<std::recursive_mutex> lock(cardMutex);
			if (pixels.size() < (size_t)sourceWidth * sourceHeight * 4)
				return false;

			context->UpdateSubresource(source.Get(), 0, nullptr, pixels.data(), (UINT)sourceWidth * 4, 0);
			D3D11_VIDEO_PROCESSOR_STREAM stream = {};
			stream.Enable = TRUE;
			stream.pInputSurface = inputView.Get();
			if (FAILED(videoContext->VideoProcessorBlt(processor.Get(), outputView.Get(), 0, 1, &stream)))
				return false;

			context->CopyResource(reading.Get(), target.Get());
			D3D11_MAPPED_SUBRESOURCE mapped = {};
			if (FAILED(context->Map(reading.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return false;
			result.resize((size_t)width * height * 4);
			for (int y = 0; y < height; y++)
				std::memcpy(&result[(size_t)y * width * 4], (const BYTE*)mapped.pData + (size_t)y * mapped.RowPitch, (size_t)width * 4);
			context->Unmap(reading.Get(), 0);
			for (size_t i = 3; i < result.size(); i += 4)
				result[i] = 255;
			return true;
		}
	};

	/* RTX HDR: the driver's video processor gets a usual picture and returns one in PQ. */
	class RtxHdrConverter : public HdrConverter
	{
	private:
		int width = 0;
		int height = 0;
		bool isWarm = false;
		std::vector<BYTE> planes; // NV12: the brightness, then the colors with half of the size.
		ComPtr<ID3D11Device> device;
		ComPtr<ID3D11DeviceContext> context;
		ComPtr<ID3D11VideoDevice> videoDevice;
		ComPtr<ID3D11VideoContext1> videoContext;
		ComPtr<ID3D11VideoProcessorEnumerator> enumerator;
		ComPtr<ID3D11VideoProcessor> processor;
		ComPtr<ID3D11Texture2D> source;
		ComPtr<ID3D11Texture2D> target;
		ComPtr<ID3D11Texture2D> reading;
		ComPtr<ID3D11VideoProcessorInputView> inputView;
		ComPtr<ID3D11VideoProcessorOutputView> outputView;

		/* The network was made for videos, so it gets the picture the way a video has it. */
		void FillPlanes(const std::vector<BYTE>& pixels)
		{
			planes.resize((size_t)width * height * 3 / 2);
			ForEachRow(height / 2, [&](int from, int to)
			{
				for (int row = from; row < to; row++)
				{
					BYTE* colors = &planes[(size_t)width * height + (size_t)row * width];
					for (int x = 0; x < width; x += 2)
					{
						int sums[3] = {};
						for (int i = 0; i < 4; i++)
						{
							int px = x + (i & 1);
							int py = row * 2 + (i >> 1);
							const BYTE* pixel = &pixels[((size_t)py * width + px) * 4];
							planes[(size_t)py * width + px] = (BYTE)(16 + ((pixel[2] * 11966 + pixel[1] * 40254 + pixel[0] * 4064 + 32768) >> 16));
							for (int k = 0; k < 3; k++)
								sums[k] += pixel[k];
						}
						colors[x] = (BYTE)((128 * 262144 + sums[2] * -6596 + sums[1] * -22189 + sums[0] * 28784 + 131072) >> 18);
						colors[x + 1] = (BYTE)((128 * 262144 + sums[2] * 28784 + sums[1] * -26145 + sums[0] * -2639 + 131072) >> 18);
					}
				}
			});
		}


	public:
		bool Create(Card& card, int newWidth, int newHeight, std::wstring& reason)
		{
			width = newWidth & ~1;
			height = newHeight & ~1;
			reason = Tr(L"RTX HDR doesn't work with this driver. A newer one is needed.");
			HMODULE library = LoadLibraryW(L"d3d11.dll");
			PFN_D3D11_CREATE_DEVICE createDevice = library != nullptr ? (PFN_D3D11_CREATE_DEVICE)(void*)GetProcAddress(library, "D3D11CreateDevice") : nullptr;
			if (createDevice == nullptr || FAILED(createDevice(card.adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
				return false;
			if (FAILED(device.As(&videoDevice)) || FAILED(context.As(&videoContext)))
				return false;

			D3D11_VIDEO_PROCESSOR_CONTENT_DESC content = {};
			content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
			content.InputFrameRate = { 30, 1 };
			content.InputWidth = content.OutputWidth = (UINT)width;
			content.InputHeight = content.OutputHeight = (UINT)height;
			content.OutputFrameRate = { 30, 1 };
			content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
			if (FAILED(videoDevice->CreateVideoProcessorEnumerator(&content, enumerator.GetAddressOf())) || FAILED(videoDevice->CreateVideoProcessor(enumerator.Get(), 0, processor.GetAddressOf())))
				return false;

			static const GUID extension = { 0xfdd62bb4, 0x620b, 0x4fd7, { 0x9a, 0xb3, 0x1e, 0x59, 0xd0, 0xd5, 0x44, 0xb3 } };
			UINT isSupported = 0;
			if (FAILED(videoContext->VideoProcessorGetStreamExtension(processor.Get(), 0, &extension, sizeof(isSupported), &isSupported)) || isSupported == 0)
				return false;

			D3D11_TEXTURE2D_DESC description = {};
			description.Width = (UINT)width;
			description.Height = (UINT)height;
			description.MipLevels = 1;
			description.ArraySize = 1;
			description.Format = DXGI_FORMAT_NV12;
			description.SampleDesc.Count = 1;
			description.Usage = D3D11_USAGE_DEFAULT;
			description.BindFlags = D3D11_BIND_RENDER_TARGET;
			if (FAILED(device->CreateTexture2D(&description, nullptr, source.GetAddressOf())))
				return false;
			description.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
			if (FAILED(device->CreateTexture2D(&description, nullptr, target.GetAddressOf())))
				return false;
			description.BindFlags = 0;
			description.Usage = D3D11_USAGE_STAGING;
			description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (FAILED(device->CreateTexture2D(&description, nullptr, reading.GetAddressOf())))
				return false;

			D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC input = {};
			input.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
			D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC output = {};
			output.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
			if (FAILED(videoDevice->CreateVideoProcessorInputView(source.Get(), enumerator.Get(), &input, inputView.GetAddressOf())) || FAILED(videoDevice->CreateVideoProcessorOutputView(target.Get(), enumerator.Get(), &output, outputView.GetAddressOf())))
				return false;

			RECT all = { 0, 0, width, height };
			videoContext->VideoProcessorSetStreamSourceRect(processor.Get(), 0, TRUE, &all);
			videoContext->VideoProcessorSetStreamDestRect(processor.Get(), 0, TRUE, &all);
			videoContext->VideoProcessorSetOutputTargetRect(processor.Get(), TRUE, &all);
			videoContext->VideoProcessorSetStreamFrameFormat(processor.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
			videoContext->VideoProcessorSetStreamAutoProcessingMode(processor.Get(), 0, FALSE);
			videoContext->VideoProcessorSetStreamColorSpace1(processor.Get(), 0, DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709);
			videoContext->VideoProcessorSetOutputColorSpace1(processor.Get(), DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);

			UINT values[3] = { 4, 3, 1 }; // Version, method, switched on.
			if (FAILED(videoContext->VideoProcessorSetStreamExtension(processor.Get(), 0, &extension, sizeof(values), values)))
				return false;
			reason.clear();
			return true;
		}

		bool Convert(const std::vector<BYTE>& pixels, std::vector<BYTE>& result) override
		{
			std::lock_guard<std::recursive_mutex> lock(cardMutex);
			if (pixels.size() < (size_t)width * height * 4)
				return false;

			FillPlanes(pixels);
			context->UpdateSubresource(source.Get(), 0, nullptr, planes.data(), (UINT)width, 0);
			D3D11_VIDEO_PROCESSOR_STREAM stream = {};
			stream.Enable = TRUE;
			stream.pInputSurface = inputView.Get();

			/* The driver loads the network while the first pictures already go through without it. */
			for (int i = isWarm ? 5 : 0; i < 6; i++)
			{
				if (FAILED(videoContext->VideoProcessorBlt(processor.Get(), outputView.Get(), 0, 1, &stream)))
					return false;
				if (isWarm == false)
				{
					context->Flush();
					Sleep(60);
				}
			}
			isWarm = true;

			context->CopyResource(reading.Get(), target.Get());
			D3D11_MAPPED_SUBRESOURCE mapped = {};
			if (FAILED(context->Map(reading.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return false;
			result.resize((size_t)width * height * 4);
			for (int y = 0; y < height; y++)
				std::memcpy(&result[(size_t)y * width * 4], (const BYTE*)mapped.pData + (size_t)y * mapped.RowPitch, (size_t)width * 4);
			context->Unmap(reading.Get(), 0);
			return true;
		}
	};

	/* The same picture with and without the extension: when both are the same, the driver ignored it. */
	static bool ChangesPicture(Card& card)
	{
		const int side = 320;
		std::vector<BYTE> pixels((size_t)side * side * 4, 255);
		for (int y = 0; y < side; y++)
		{
			for (int x = 0; x < side; x++)
			{
				bool isLight = ((x * x + y * y) / 900) % 2 == 0 || (x + y) % 37 < 3;
				BYTE* pixel = &pixels[((size_t)y * side + x) * 4];
				pixel[0] = isLight ? 210 : 40;
				pixel[1] = isLight ? 200 : 60;
				pixel[2] = isLight ? 220 : 30;
			}
		}
		VideoSession plain;
		VideoSession enhanced;
		std::vector<BYTE> first;
		std::vector<BYTE> second;
		MotionField motion;
		if (plain.Create(card, side, side, side * 2, side * 2, false) == false || enhanced.Create(card, side, side, side * 2, side * 2, true) == false)
			return false;

		/* Some drivers need a few pictures until the network is loaded. */
		for (int i = 0; i < 6; i++)
		{
			if (plain.Run(pixels, motion, false, 33.0f, first) == false || enhanced.Run(pixels, motion, false, 33.0f, second) == false)
				return false;
			long long difference = 0;
			for (size_t k = 0; k < first.size(); k++)
				difference += std::abs((int)first[k] - (int)second[k]);
			if (difference > (long long)first.size() / 8)
				return true;
			Sleep(60);
		}
		return false;
	}
}




bool QuickCut::UpscaleCard::IsSupported(CardUpscaler upscaler, std::wstring& reason)
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	Card& card = GetCard();
	OpenCard(card);
	reason.clear();
	bool isForDriver = upscaler == CardUpscaler::NvidiaVideo || upscaler == CardUpscaler::IntelVideo;
	if (sizeof(void*) == 4 && isForDriver == false)
	{
		reason = Tr(L"It needs the 64-bit version of QuickCut.");
		return false;
	}
	if (card.adapter == nullptr || (card.device == nullptr && isForDriver == false))
	{
		reason = Tr(L"It needs a graphics card with Direct3D 12.");
		return false;
	}

	switch (upscaler)
	{
		case CardUpscaler::Fsr2:
		case CardUpscaler::Fsr3:
		case CardUpscaler::Fsr4:
			OpenFsr(card, false);
			if (FindFsrVersion(card.upscalers, upscaler == CardUpscaler::Fsr2 ? '2' : upscaler == CardUpscaler::Fsr3 ? '3' : '4') != nullptr)
				return true;
			reason = upscaler == CardUpscaler::Fsr4 && card.upscalers.empty() == false ? Tr(L"FSR 4 needs a Radeon RX 6000 or newer and a current driver.") : Tr(L"The library doesn't work with this card.");
			return false;

		case CardUpscaler::Xess:
		{
			if (card.xess == nullptr)
				card.xess = UpscaleLibraries::Load(UpscaleLibrary::Xess);
			Xess::CreateFunction create = card.xess != nullptr ? (Xess::CreateFunction)(void*)GetProcAddress(card.xess, "xessD3D12CreateContext") : nullptr;
			Xess::DestroyFunction destroy = card.xess != nullptr ? (Xess::DestroyFunction)(void*)GetProcAddress(card.xess, "xessDestroyContext") : nullptr;
			void* context = nullptr;
			if (create != nullptr && destroy != nullptr && create(card.device.Get(), &context) >= 0)
			{
				destroy(context);
				return true;
			}
			reason = Tr(L"The library doesn't work with this card.");
			return false;
		}

		case CardUpscaler::Dlss:
			if (card.vendor != vendorNvidia)
			{
				reason = Tr(L"DLSS needs a GeForce RTX card.");
				return false;
			}
			OpenNgx(card);
			reason = card.ngxProblem;
			return card.ngxParameters != nullptr;

		default:
		{
			bool isNvidia = upscaler == CardUpscaler::NvidiaVideo;
			if (card.vendor != (isNvidia ? vendorNvidia : vendorIntel))
			{
				reason = isNvidia ? Tr(L"It needs a GeForce RTX card.") : Tr(L"It needs an Intel Arc or a newer Intel processor.");
				return false;
			}
			static int state = -1;
			if (state < 0)
				state = ChangesPicture(card) ? 1 : 0;
			if (state == 0)
				reason = isNvidia ? Tr(L"The driver ignores it. Turn on \"RTX video enhancement\" in the NVIDIA app.") : Tr(L"The driver ignores it.");
			return state == 1;
		}
	}
}

std::unique_ptr<QuickCut::HdrConverter> QuickCut::UpscaleCard::OpenHdr(int width, int height, std::wstring& reason)
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	Card& card = GetCard();
	OpenCard(card);
	if (card.adapter == nullptr || card.vendor != vendorNvidia)
	{
		reason = Tr(L"RTX HDR needs a GeForce RTX card.");
		return nullptr;
	}

	std::unique_ptr<RtxHdrConverter> converter = std::make_unique<RtxHdrConverter>();
	if (converter->Create(card, width, height, reason) == false)
		return nullptr;
	return converter;
}

std::wstring QuickCut::UpscaleCard::GetCardName()
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	OpenCard(GetCard());
	return GetCard().name;
}

std::wstring QuickCut::UpscaleCard::GetVersion(CardUpscaler upscaler)
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	Card& card = GetCard();
	if (upscaler <= CardUpscaler::Fsr4)
	{
		const std::pair<uint64_t, std::string>* version = FindFsrVersion(card.upscalers, upscaler == CardUpscaler::Fsr2 ? '2' : upscaler == CardUpscaler::Fsr3 ? '3' : '4');
		return version != nullptr ? std::wstring(version->second.begin(), version->second.end()) : L"";
	}
	if (upscaler == CardUpscaler::Xess && card.xess != nullptr)
	{
		Xess::Version version;
		Xess::GetVersionFunction getVersion = (Xess::GetVersionFunction)(void*)GetProcAddress(card.xess, "xessGetVersion");
		if (getVersion != nullptr && getVersion(&version) >= 0)
			return std::to_wstring(version.major) + L"." + std::to_wstring(version.minor) + L"." + std::to_wstring(version.patch);
	}
	return L"";
}

std::unique_ptr<QuickCut::CardSession> QuickCut::UpscaleCard::Open(CardUpscaler upscaler, int sourceWidth, int sourceHeight, int width, int height, int model, float sharpness)
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	std::wstring reason;
	if (sourceWidth < 32 || sourceHeight < 32 || width < sourceWidth || height < sourceHeight || IsSupported(upscaler, reason) == false)
		return nullptr;

	Card& card = GetCard();
	std::unique_ptr<Session12> session;
	switch (upscaler)
	{
		case CardUpscaler::Fsr2:
		case CardUpscaler::Fsr3:
		case CardUpscaler::Fsr4:
			session = std::make_unique<FsrSession>(card, FindFsrVersion(card.upscalers, upscaler == CardUpscaler::Fsr2 ? '2' : upscaler == CardUpscaler::Fsr3 ? '3' : '4')->first, sourceWidth, sourceHeight, width, height, sharpness);
			break;

		case CardUpscaler::Xess: session = std::make_unique<XessSession>(card, sourceWidth, sourceHeight, width, height); break;
		case CardUpscaler::Dlss: session = std::make_unique<DlssSession>(card, sourceWidth, sourceHeight, width, height, model); break;

		default:
		{
			std::unique_ptr<VideoSession> video = std::make_unique<VideoSession>();
			if (video->Create(card, sourceWidth, sourceHeight, width, height, true) == false)
				return nullptr;
			return video;
		}
	}
	if (session->Create() == false)
		return nullptr;
	return session;
}

bool QuickCut::UpscaleCard::CanGenerate(std::wstring& reason)
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	Card& card = GetCard();
	OpenCard(card);
	reason.clear();
	if (sizeof(void*) == 4)
	{
		reason = Tr(L"It needs the 64-bit version of QuickCut.");
		return false;
	}
	if (card.device == nullptr)
	{
		reason = Tr(L"It needs a graphics card with Direct3D 12.");
		return false;
	}
	OpenFsr(card, true);
	if (FindFsrVersion(card.generators, '3') != nullptr)
		return true;
	reason = Tr(L"The library doesn't work with this card.");
	return false;
}

std::unique_ptr<QuickCut::CardSession> QuickCut::UpscaleCard::OpenGenerator(int width, int height)
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	std::wstring reason;
	if (width < 64 || height < 64 || CanGenerate(reason) == false)
		return nullptr;

	/* The version with a network needs the newest cards, the one before it runs on all of them. */
	Card& card = GetCard();
	const std::pair<uint64_t, std::string>* version = FindFsrVersion(card.generators, '4');
	for (const std::pair<uint64_t, std::string>* tried : { version, FindFsrVersion(card.generators, '3') })
	{
		if (tried == nullptr)
			continue;
		std::unique_ptr<GeneratorSession> session = std::make_unique<GeneratorSession>(card, tried->first, width, height);
		if (session->Create())
			return session;
	}
	return nullptr;
}

void QuickCut::UpscaleCard::Forget()
{
	std::lock_guard<std::recursive_mutex> lock(cardMutex);
	Card& card = GetCard();
	card.upscalers.clear();
	card.generators.clear();
	if (card.ngxParameters == nullptr)
		card.isNgxTried = false;
}
