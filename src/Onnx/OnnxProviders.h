#pragma once

#include "onnxruntime_cxx_api.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// The GPU execution provider of each platform: DirectML on Windows, CUDA on Linux, and
// CoreML on macOS. Elsewhere there is none, and a session runs on the CPU.
namespace OnnxProviders
{
/// What a provider that compiles a graph for its device is told about the graph. Only CoreML
/// is such a provider. DirectML and CUDA run the graph as it is and ignore all of it.
struct GpuProviderConfig
{
	/// The size of each named dimension of the graph's inputs that the model leaves open.
	/// CoreML takes a graph whole only when these leave no shape in it open.
	std::vector<std::pair<std::string, int64_t>> fixedDimensions;

	/// The folder the compiled graph is kept in between sessions, made if it is missing.
	/// Empty compiles it for every session. The provider names its entry by the model alone, so a caller that
	/// compiles one model for several sets of dimensions gives each set its own folder.
	std::string compiledModelCacheDirectory;
};

/// The name a session reports as its active provider when it runs on the GPU:
/// "DirectML" on Windows, "CUDA" on Linux, "CoreML" on macOS, "none" elsewhere.
const char* getGpuProviderName();

/// Attaches the platform's GPU provider to the session options, with the session options
/// it requires. Throws std::exception on any failure and leaves the CPU fallback to the
/// caller, so a caller builds fresh options for its CPU session.
/// - Windows: DirectML on the adapter DXGI ranks first for high performance, with memory
///   pattern optimization off and sequential execution. The adapter's name is logged
///   once per process.
/// - Linux: CUDA, once the installed NVIDIA driver is known to support CUDA 12, with the
///   NVIDIA libraries beside the ONNX Runtime library loaded first.
/// - macOS: CoreML in its ML Program format on every compute unit. The Ort::Env must
///   exist first. A graph CoreML cannot build can end the process inside the system's
///   compiler, with nothing thrown, so a caller attaches it only to graphs known to build.
void appendGpuProvider(Ort::SessionOptions& sessionOptions, const GpuProviderConfig& config= GpuProviderConfig());

/// Whether appendGpuProvider succeeds on this machine, tried on scratch session options.
/// The reason it does not is logged. On macOS the Ort::Env must exist first, as for
/// appendGpuProvider.
bool isGpuProviderAvailable();
}; // namespace OnnxProviders
