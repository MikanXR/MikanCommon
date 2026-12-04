#pragma once

#include "onnxruntime_cxx_api.h"

// The GPU execution provider of each platform: DirectML on Windows and CUDA on Linux.
// Elsewhere there is none, and a session runs on the CPU.
namespace OnnxProviders
{
/// The name a session reports as its active provider when it runs on the GPU:
/// "DirectML" on Windows, "CUDA" on Linux, "none" elsewhere.
const char* getGpuProviderName();

/// Attaches the platform's GPU provider to the session options, with the session options
/// it requires. Throws std::exception on any failure and leaves the CPU fallback to the
/// caller, so a caller builds fresh options for its CPU session.
/// - Windows: DirectML on the adapter DXGI ranks first for high performance, with memory
///   pattern optimization off and sequential execution. The adapter's name is logged
///   once per process.
/// - Linux: CUDA, once the installed NVIDIA driver is known to support CUDA 12, with the
///   NVIDIA libraries beside the ONNX Runtime library loaded first.
void appendGpuProvider(Ort::SessionOptions& sessionOptions);

/// Whether appendGpuProvider succeeds on this machine, tried on scratch session options.
/// The reason it does not is logged.
bool isGpuProviderAvailable();
}; // namespace OnnxProviders
