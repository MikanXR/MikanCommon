# Origins and borrowed code

## Where these sources came from

The files under `src/` were extracted from [MikanXR](https://github.com/MikanXR/MikanXR) at `039d1708` and [MikanTrack](https://github.com/MikanXR/MikanTrack) at `66271429`, by the same author, and merged where the two copies had diverged. MikanXR's versions are the base. From MikanTrack came the zero-padded log timestamp, `openFileWithDefaultApplication`, `UsbDeviceIds`, the UVC auto exposure priority control, and the camera sample profiler zone.

A second pass took from MikanXR at `8b51de56`: `OSUtils`, the V4L2 capture backend under `src/V4L2Video`, `copyString` and `compareIgnoreCase`, and the frame processor's callback mutex. `OSUtils::openFileWithDefaultApplication` replaced the copy that had come from MikanTrack.

The `MATH` set took `MathUtility`, `MathGLM` and `Transform.h` from MikanXR at `73d4cfb8`, and `glm_shortest_arc` from MikanTrack at `6b17cc2`.

`MikanProfiler.h` is MikanXR's at `73d4cfb8`, with its start and stop macros made empty for a profiler client that runs for the life of the process, which is how MikanTrack builds its own.

`FrameTimer` in the `APP` set is MikanXR's at `496106b0`, unchanged. MikanTrack's copy was the same file.

`AutomationProtocol` and `AutomationSocket` in the `APP` set are MikanXR's at `28888e34`. From MikanTrack at `28dab07` the socket took the ephemeral port with `getBoundPort`, and starting and stopping Winsock for itself.

The `OPENCV` set is MikanXR's `OpenCVFwd.h`, `MathOpenCV` and `MathTypeConversion` at `14d4e453`. MikanTrack's copies at `973d936` were the same, apart from three converters for MikanXR's VR device pose types, which stay in MikanXR.

`CameraMath` in the `OPENCV` set merges MikanXR's at `681cd4d3` with MikanTrack's at `77de196`. From MikanTrack came the lens solve (k6 held at zero, corners matched by id, the plausibility gate, per-view errors), the solve that drops outlier views, and the intrinsics built from a camera matrix or a nominal field of view. From MikanXR came the square marker pose solve, the geometry point lookup by id, the pinhole intrinsics, the default intrinsics' matrix layout, and the pixel row flip in the OpenGL projection.

The pattern finders in the `CALIBRATION` set merge MikanTrack's at `4adcc34` with MikanXR's at `11c9d32e`. MikanTrack's are the base: finders built from a frame size and handed a frame and a lens, the read of the current pattern that commits nothing, the chessboard finder for phone screens, and the lens pattern factory. From MikanXR came the ArUco finder's square marker pose solve and its pose from a still image, the ChArUco finder's opt-in partial boards with their corner span rule, the board geometry and corner set functions, and the lists of detected markers. MikanXR's finders also held its drawing and its marker lookups through the project, which stay in MikanXR.

`MonoLensDistortionCalibrator` in the `CALIBRATION` set is MikanTrack's at `1b8473c`, with a reset that waits for its solve and a read of the captured views' outlines added. MikanXR's calibrator at `f9327428`, which captured on a key press from its distortion view, contributed nothing to it and is replaced by it.

`HashUtils` in the `UTILITY` set is MikanXR's at `9aafd8c5`, with its two platform bodies folded into one hasher and a hash of a buffer in memory added, which is what MikanTrack hashes a loaded avatar with.

`CudaDriverUtils` in the `UTILITY` set is MikanXR's at `bcbb8664`, unchanged.

`OnnxProviders` in the `ONNX` set is drawn from the two applications' `OnnxSession`. From MikanXR at `bcbb8664` came the CUDA branch (the driver version check, the preload of the NVIDIA libraries beside the ONNX Runtime library, the arena and convolution search options) and the probe that reports whether the provider attaches. From MikanTrack at `d2e155f` came the DirectML branch: the high-performance adapter through `SessionOptionsAppendExecutionProvider_DML2`, the session options DirectML requires, and the adapter's name in the log, now once per process. MikanXR's DirectML branch, which took adapter 0, contributed nothing to it.

## Adapted third-party code

- `src/WMFVideo/WMFDeviceList.cpp`: device enumeration adapted from Evgeny Pereguda's CodeProject article "Capturing Video from Web-camera on Windows 7 and 8 by using Media Foundation" (https://www.codeproject.com/Tips/559437/Capturing-Video-from-Web-camera-on-Windows-and-by). The file header names it.
