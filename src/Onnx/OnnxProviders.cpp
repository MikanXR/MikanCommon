#include "OnnxProviders.h"

#include "Logger.h"

#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
#include "dml_provider_factory.h"

#include <dxgi1_6.h>
#elif defined(__linux__)
#include "CudaDriverUtils.h"

#include <dlfcn.h>
#elif defined(__APPLE__)
#include <unordered_map>
#endif

namespace
{
#if defined(_WIN32)
const char* k_gpuProviderName= "DirectML";

// Name of the adapter DXGI ranks first for high performance, which is the adapter the
// DirectML provider's HighPerformance preference resolves to
std::string describeHighPerformanceAdapter()
{
	std::string name= "unknown";

	IDXGIFactory6* factory= nullptr;
	if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
	{
		IDXGIAdapter1* adapter= nullptr;
		if (SUCCEEDED(
				factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter))))
		{
			DXGI_ADAPTER_DESC1 desc= {};
			char utf8Name[256]= {};
			if (SUCCEEDED(adapter->GetDesc1(&desc))
				&& WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, utf8Name, (int)sizeof(utf8Name), nullptr,
									   nullptr)
					   > 0)
			{
				name= utf8Name;
			}
			adapter->Release();
		}
		factory->Release();
	}

	return name;
}

// Adds the DirectML provider on the highest-performance GPU. The device-index form of
// this call takes adapter 0, which on a hybrid-GPU laptop is the integrated GPU.
void appendPlatformGpuProvider(Ort::SessionOptions& sessionOptions, const OnnxProviders::GpuProviderConfig&)
{
	// DirectML requires memory pattern optimization off and sequential execution
	sessionOptions.DisableMemPattern();
	sessionOptions.SetExecutionMode(ORT_SEQUENTIAL);

	const OrtDmlApi* dmlApi= nullptr;
	Ort::ThrowOnError(
		Ort::GetApi().GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void**>(&dmlApi)));

	OrtDmlDeviceOptions deviceOptions= {};
	deviceOptions.Preference= OrtDmlPerformancePreference::HighPerformance;
	deviceOptions.Filter= OrtDmlDeviceFilter::Gpu;
	Ort::ThrowOnError(dmlApi->SessionOptionsAppendExecutionProvider_DML2(sessionOptions, &deviceOptions));

	static std::once_flag s_adapterLoggedFlag;
	std::call_once(s_adapterLoggedFlag,
				   []()
				   {
					   MIKAN_MT_LOG_INFO("OnnxProviders::appendGpuProvider")
						   << "DirectML adapter: " << describeHighPerformanceAdapter();
				   });
}
#elif defined(__linux__)
const char* k_gpuProviderName= "CUDA";

// The CUDA release the provider library and the NVIDIA libraries beside it are built for
constexpr int k_requiredCudaDriverVersion= 12000;

// The NVIDIA libraries the CUDA provider library names as its dependencies, each after
// the ones it depends on itself. libnvrtc-builtins is not one of them: libnvrtc opens it by
// name when it first compiles, which finds it only beside libnvrtc or already loaded.
const char* k_cudaLibraryNames[]= {
	"libcudart.so.12",
	"libnvrtc.so.12",
	"libnvrtc-builtins.so.12.4",
	"libcublasLt.so.12",
	"libcublas.so.12",
	"libcurand.so.10",
	"libcufft.so.11",
	"libcudnn_graph.so.9",
	"libcudnn_ops.so.9",
	"libcudnn_cnn.so.9",
	"libcudnn_adv.so.9",
	"libcudnn_engines_precompiled.so.9",
	"libcudnn_engines_runtime_compiled.so.9",
	"libcudnn_heuristic.so.9",
	"libcudnn.so.9",
};

// Where an NVIDIA library sits for the ONNX Runtime library in runtimeDirectory: beside it,
// which is how an app unpacked alone carries them, or in the nvidia folder beside the app's
// own folder, which is the one copy the apps of a package share. Empty when it is in neither.
std::filesystem::path findCudaLibrary(const std::filesystem::path& runtimeDirectory, const char* libraryName)
{
	const std::filesystem::path candidatePaths[]= {
		runtimeDirectory / libraryName,
		runtimeDirectory.parent_path() / "nvidia" / libraryName,
	};
	for (const std::filesystem::path& candidatePath : candidatePaths)
	{
		std::error_code errorCode;
		if (std::filesystem::exists(candidatePath, errorCode))
			return candidatePath;
	}

	return std::filesystem::path();
}

// Loads the NVIDIA libraries the app carries or shares. The provider library carries no
// run path, so the loader would look for them in the system folders alone, and a library
// already loaded under the name it asks for is what it takes. A machine where the app has
// none is left to the system folders, and a machine with neither fails when the provider
// is appended.
void preloadCudaLibraries()
{
	static std::once_flag s_onceFlag;
	std::call_once(s_onceFlag,
				   []()
				   {
					   Dl_info runtimeInfo= {};
					   if (dladdr(reinterpret_cast<const void*>(&OrtGetApiBase), &runtimeInfo) == 0
						   || runtimeInfo.dli_fname == nullptr)
						   return;

					   const std::filesystem::path runtimeDirectory=
						   std::filesystem::path(runtimeInfo.dli_fname).parent_path();
					   for (const char* libraryName : k_cudaLibraryNames)
					   {
						   const std::filesystem::path libraryPath= findCudaLibrary(runtimeDirectory, libraryName);
						   if (libraryPath.empty())
							   continue;

						   // Never closed: the provider keeps using it for the life of the process
						   if (dlopen(libraryPath.c_str(), RTLD_NOW | RTLD_GLOBAL) == nullptr)
						   {
							   MIKAN_MT_LOG_WARNING("OnnxProviders::preloadCudaLibraries")
								   << "Unable to load " << libraryPath.string() << ": " << dlerror();
						   }
					   }
				   });
}

void appendPlatformGpuProvider(Ort::SessionOptions& sessionOptions, const OnnxProviders::GpuProviderConfig&)
{
	// Asked first, since the provider library crashes as it loads on a machine that has
	// the NVIDIA libraries and no NVIDIA driver under them
	if (CudaDriverUtils::getInstalledCudaDriverVersion() < k_requiredCudaDriverVersion)
		throw std::runtime_error("no NVIDIA driver that supports CUDA 12 is installed");

	preloadCudaLibraries();

	OrtCUDAProviderOptionsV2* cudaOptions= nullptr;
	Ort::ThrowOnError(Ort::GetApi().CreateCUDAProviderOptions(&cudaOptions));
	// The arena grows by what a request asks for, where the default doubles it, and the
	// convolution search does not benchmark every algorithm with a workspace of its own.
	// Both defaults spend device memory a small card does not have.
	const char* optionKeys[]= {"arena_extend_strategy", "cudnn_conv_algo_search"};
	const char* optionValues[]= {"kSameAsRequested", "HEURISTIC"};
	OrtStatus* status= Ort::GetApi().UpdateCUDAProviderOptions(cudaOptions, optionKeys, optionValues, 2);
	if (status == nullptr)
		status= Ort::GetApi().SessionOptionsAppendExecutionProvider_CUDA_V2(sessionOptions, cudaOptions);
	Ort::GetApi().ReleaseCUDAProviderOptions(cudaOptions);
	Ort::ThrowOnError(status);
}
#elif defined(__APPLE__)
const char* k_gpuProviderName= "CoreML";

void appendPlatformGpuProvider(Ort::SessionOptions& sessionOptions, const OnnxProviders::GpuProviderConfig& config)
{
	// CoreML takes a graph whole only when every shape in it is known as the session is built
	for (const std::pair<std::string, int64_t>& fixedDimension : config.fixedDimensions)
	{
		Ort::ThrowOnError(Ort::GetApi().AddFreeDimensionOverrideByName(sessionOptions, fixedDimension.first.c_str(),
																	   fixedDimension.second));
	}

	std::unordered_map<std::string, std::string> providerOptions= {
		{"ModelFormat", "MLProgram"},
		{"MLComputeUnits", "ALL"},
	};
	if (!config.compiledModelCacheDirectory.empty())
	{
		// A folder that cannot be made leaves the graph compiled for every session
		std::error_code errorCode;
		std::filesystem::create_directories(config.compiledModelCacheDirectory, errorCode);
		if (!errorCode)
			providerOptions["ModelCacheDirectory"]= config.compiledModelCacheDirectory;
	}

	sessionOptions.AppendExecutionProvider("CoreML", providerOptions);
}
#else
const char* k_gpuProviderName= "none";

void appendPlatformGpuProvider(Ort::SessionOptions&, const OnnxProviders::GpuProviderConfig&)
{
	throw std::runtime_error("no GPU execution provider is supported on this platform");
}
#endif
} // namespace

namespace OnnxProviders
{
const char* getGpuProviderName() { return k_gpuProviderName; }

void appendGpuProvider(Ort::SessionOptions& sessionOptions, const GpuProviderConfig& config)
{
	appendPlatformGpuProvider(sessionOptions, config);
}

bool isGpuProviderAvailable()
{
	try
	{
		Ort::SessionOptions sessionOptions;
		appendGpuProvider(sessionOptions);
		return true;
	}
	catch (const std::exception& e)
	{
		MIKAN_MT_LOG_WARNING("OnnxProviders::isGpuProviderAvailable")
			<< k_gpuProviderName << " unavailable: " << e.what();
		return false;
	}
}
}; // namespace OnnxProviders
