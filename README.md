# MikanCommon

Source files shared by [MikanXR](https://github.com/MikanXR/MikanXR) and [MikanTrack](https://github.com/MikanXR/MikanTrack). Each application fetches this repo at a pinned commit and compiles the files into its own targets, so a fix lands once.

MikanCommon builds no library. MikanXR compiles these files into `MikanUtility.dll`, `MikanCoreApp.dll`, `MikanMath.dll`, its editor and its camera capture plugins. MikanTrack compiles them into its one executable. The files are the same, and the export headers and definitions around them belong to each application.

## Source sets

| Set | Folder | Contents |
|---|---|---|
| `UTILITY` | `src/Utility` | `CudaDriverUtils`, `HashUtils`, `OSUtils`, `PathUtils`, `StringUtils`, `UsbDeviceIds`, `MemoryUtils.h` |
| `COREAPP` | `src/CoreApp` | `Logger`, `ThreadUtils`, `WorkerThread`, `MikanProfiler.h` |
| `MATH` | `src/Math` | `MathUtility`, `MathGLM`, `Transform.h`: scalar helpers, GLM vector, quaternion and matrix helpers, and the `GlmTransform` class |
| `APP` | `src/App` | `FrameTimer`, the frame cap of an application's main loop. `AutomationProtocol` and `AutomationSocket`, the text command channel's framing and its one-client TCP line socket |
| `OPENCV` | `src/OpenCV` | `OpenCVFwd.h`, forward declarations of the OpenCV types. `MathOpenCV`, averages of points, vectors and quaternions. `MathTypeConversion`, the converters between GLM, OpenCV and an application's Mikan math types. `CameraMath`, the lens solve, the pattern and square marker pose solves, and the conversions from a calibrated camera to an OpenGL projection, pose and pixel ray |
| `CALIBRATION` | `src/Calibration` | The calibration pattern finders: a base class and the ArUco marker, ChArUco board and chessboard finders, which find a pattern in a grayscale frame and solve its pose. `CalibrationPatternTypes.h`, the pattern kinds and the description of a lens calibration pattern. `MonoLensDistortionCalibrator`, which captures a lens pattern held still in different places, solves the lens from the captures, and writes the capture set as JSON |
| `VIDEO` | `src/Video` | The video device interfaces: `IVideoDevice.h`, `IUsbVideoDevice.h`, `IUsbVideoDeviceManager.h` |
| `WMFVIDEO` | `src/WMFVideo` | The Windows Media Foundation capture backend: device enumeration, hotplug, the source reader callback, the vendor decoder workarounds |
| `V4L2VIDEO` | `src/V4L2Video` | The Linux V4L2 capture backend: device enumeration, hotplug, the capture stream, the Motion-JPEG decoder |
| `AVFVIDEO` | `src/AVFVideo` | The macOS AVFoundation capture backend: device enumeration, hotplug, the capture session, camera access, and a USB camera's settings through UVC requests over IOKit |
| `ONNX` | `src/Onnx` | `OnnxProviders`, the GPU execution provider an application's ONNX Runtime sessions try first: DirectML on the high-performance adapter on Windows, CUDA on Linux. It names the provider, attaches it to a session's options with the options it requires, and asks whether it attaches on this machine |

`cmake/MikanCommonSources.cmake` sets three variables per set: `MIKAN_COMMON_<SET>_INCLUDE_DIR`, `MIKAN_COMMON_<SET>_HEADERS` and `MIKAN_COMMON_<SET>_SOURCES`. It also sets the libraries some sets link:

- `MIKAN_COMMON_UTILITY_LIBS`, what the `UTILITY` set links
- `MIKAN_COMMON_WMFVIDEO_LIBS`, the system libraries the WMF backend links
- `MIKAN_COMMON_V4L2VIDEO_LIBS`, the imported target the V4L2 backend links
- `MIKAN_COMMON_AVFVIDEO_LIBS`, the system frameworks the AVFoundation backend links
- `MIKAN_COMMON_ONNX_LIBS`, the system library the `ONNX` set links

Every set is defined on every platform. A consumer compiles `WMFVIDEO` on Windows, `V4L2VIDEO` on Linux, and `AVFVIDEO` on macOS. Each implements the interfaces in `VIDEO`, and the other sets compile on every platform. `MIKAN_COMMON_UTILITY_LIBS` and `MIKAN_COMMON_ONNX_LIBS` are the variables whose values differ by platform.

## Consuming it

```cmake
include(FetchContent)
FetchContent_Declare(
	MikanCommon
	GIT_REPOSITORY "https://github.com/MikanXR/MikanCommon"
	GIT_TAG        "<full commit sha>"
)
FetchContent_MakeAvailable(MikanCommon)
include(${mikancommon_SOURCE_DIR}/cmake/MikanCommonSources.cmake)

add_executable(MyApp ... ${MIKAN_COMMON_UTILITY_SOURCES} ${MIKAN_COMMON_COREAPP_SOURCES})
target_include_directories(MyApp PRIVATE ${MIKAN_COMMON_UTILITY_INCLUDE_DIR} ${MIKAN_COMMON_COREAPP_INCLUDE_DIR})
```

The pin is a full commit SHA, never a branch, so a build is reproducible and an update is a reviewed one-line change.

### What the consuming target supplies

- `MikanUtilityExport.h`, defining `MIKAN_UTILITY_FUNC(rval)` and `MIKAN_UTILITY_CLASS`, for the `UTILITY` set.

- For the `UTILITY` set, `MIKAN_COMMON_UTILITY_LIBS` linked. `HashUtils` hashes through the platform's own SHA256: `bcrypt` on Windows, CommonCrypto on macOS, which is part of the system library and leaves the variable empty, and OpenSSL's libcrypto on Linux, where the consuming project calls `find_package(OpenSSL REQUIRED)` first. On Linux the variable also names the dynamic loader, which `CudaDriverUtils` opens the NVIDIA driver library through.

- `MikanCoreAppExport.h`, defining `MIKAN_COREAPP_FUNC(rval)` and `MIKAN_COREAPP_CLASS`, for the `COREAPP` set.

- `MikanMathExport.h`, defining `MIKAN_MATH_FUNC(rval)` and `MIKAN_MATH_CLASS`, for the `MATH` set.

- GLM on the include path, for the `MATH` set. The set compiles against the GLM commit each application pins. A consumer whose GLM requires `GLM_ENABLE_EXPERIMENTAL` for the `gtx` headers defines it on the target.

- For profiler zones, the definition `MIKAN_TRACY`, the `public` folder of Tracy v0.15.0 on the include path, and the Tracy client linked or compiled in. `MikanProfiler.h` in the `COREAPP` set wraps Tracy in the `MIKAN_PROFILE_*` macros. A target without `MIKAN_TRACY` gets empty macros and needs nothing of Tracy. The macros follow the lifetime the client was built for: `MIKAN_PROFILE_STARTUP` and `MIKAN_PROFILE_SHUTDOWN` start and stop a client built with `TRACY_MANUAL_LIFETIME` and `TRACY_DELAYED_INIT`, and are empty for one that runs for the life of the process.

- For the `APP` set, the `COREAPP` include folder, since `AutomationSocket` logs through `Logger.h`. The set compiles into the application itself, an executable or the library that holds its main loop, and has no export macro. On Windows it needs `ws2_32`, which MSVC links from a pragma in the source. A unity build sets `SKIP_UNITY_BUILD_INCLUSION` on `MIKAN_COMMON_APP_NO_UNITY_SOURCES`, since the socket includes `winsock2.h`.

- For the `OPENCV` set, OpenCV 4.7 or later on the include path with its core and calib3d modules linked, GLM, and the `MATH` and `COREAPP` include folders. Like `APP`, the set compiles into the application itself and has no export macro.

- For the `OPENCV` set, the application's own `MikanMathTypes.h`, `MikanVideoSourceTypes.h` and `MikanCameraTypes.h` on the include path. `MathTypeConversion` names the Mikan types and each application defines them: MikanXR's are its client API types and MikanTrack's are plain structs. The vector, quaternion, rotator, transform, distortion and camera intrinsics types are read by field name. `MikanMatrix3d`, `MikanMatrix4x3d` and `MikanMatrix4f` are read as column-major arrays of their component type, so their storage order is part of the contract. A matrix type of the wrong size fails to compile. One of the right size in another order does not. The headers under `standalone/` are the smallest form that satisfies the converters.

- For the `CALIBRATION` set, the `OPENCV` set and all it needs, OpenCV's objdetect and imgproc modules linked, and nlohmann json 3.11 or later on the include path as `nlohmann/json.hpp`. It compiles into the application itself and has no export macro. A finder holds no application types: it is built from a frame size, handed a grayscale frame with `setGrayscaleFrame` and a lens with `setCameraIntrinsics`, and draws nothing. `CalibrationPatternTypes.h` includes nothing of OpenCV, so an application's settings headers can take the pattern enums from it. The lens calibrator is handed each grayscale frame with its sequence number and capture time, and solves on a thread of its own.

- The compile definitions `MIKAN_PROJECTS_FOLDER_NAME` and `MIKAN_FONT_FOLDER_NAME`, as quoted strings, on the target that compiles `PathUtils.cpp`. They name the folder under Documents that holds the application's projects and the folder under `resources` that holds its fonts. The file fails to compile without them.

A target that builds a DLL makes the export macros `__declspec(dllexport)`. A target that compiles the files into an executable makes them empty. The headers under `standalone/` are the empty form.

- For the `ONNX` set, the `COREAPP` and `UTILITY` include folders, the headers of ONNX Runtime 1.20 on the include path with its library linked, and `MIKAN_COMMON_ONNX_LIBS` linked: `dxgi` on Windows, which names the DirectML adapter, and the dynamic loader on Linux. On Windows the runtime is the DirectML package, which holds `dml_provider_factory.h`. On Linux the CUDA provider attaches with the GPU package and the NVIDIA libraries it loads, from beside the runtime library, from an `nvidia` folder beside the runtime library's folder (the one copy the apps of a package share), or from the system folders, under a driver that supports CUDA 12. With the CPU package it fails to attach. `nvidia/runtime.txt` lists the NVIDIA redistributable archives those libraries come from, each with the sha256 NVIDIA publishes for it, and `nvidia/fetch-nvidia.sh` fetches them into a folder: it checks each archive against its sha256, keeps the libraries unchanged under the versioned names the loader asks for, leaves out the ones the provider does not load, and puts each archive's license text beside them. An application's setup script runs it for a build, an application ships both files so a person can fetch the libraries into its folder, and a package fetches them once into the shared `nvidia` folder. Like `APP`, the set compiles into the application itself and has no export macro.

- For the `ONNX` set, a caller that handles the failure. `appendGpuProvider` throws on any failure and leaves the CPU session to the caller, built from fresh options, since a failed append can leave the options it was given half set.

The `WMFVIDEO` set expects `MFStartup` to have been called by the application before the device manager starts.

The `V4L2VIDEO` set links libjpeg. The consuming project calls `find_package(JPEG REQUIRED)` before it links `MIKAN_COMMON_V4L2VIDEO_LIBS`.

The `AVFVIDEO` set has two Objective-C++ files, listed apart in `MIKAN_COMMON_AVFVIDEO_OBJCXX_SOURCES`. The consuming project enables the `OBJCXX` language, compiles those two with `-fobjc-arc`, and keeps them out of a unity build. The application's `Info.plist` needs `NSCameraUsageDescription`, without which macOS ends the process at the first camera request. The standalone build here does not compile the set.

### Working on MikanCommon and an application together

Point the application's build at a local checkout, and both build against the same working copy before anything is committed:

```bash
cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_MIKANCOMMON=D:/Github/git-MikanXR/MikanCommon
```

The override is a cache entry, so the build directory keeps it until it is cleared with `-UFETCHCONTENT_SOURCE_DIR_MIKANCOMMON`. A build made through the override is not a build of the pinned commit.

## Building it on its own

The standalone build compiles and links every set the platform uses twice, once the way each consumer does:

- `MikanCommonStandaloneUnity`: a unity build against MikanXR's GLM commit and nlohmann json release, with a Tracy client the program starts and stops and the full `windows.h` on Windows, as MikanXR compiles
- `MikanCommonStandaloneLean`: one translation unit per file against MikanTrack's GLM commit and nlohmann json release, with a Tracy client that runs for the life of the process and `WIN32_LEAN_AND_MEAN` on Windows, as MikanTrack compiles

The configure step fetches both GLM commits and both nlohmann json releases as headers, and Tracy's sources, whose client is compiled into each executable. When an application moves its GLM, nlohmann json or Tracy pin, the matching entry in `CMakeLists.txt` moves with it.

OpenCV is not fetched. The build links whichever OpenCV the `OpenCV_DIR` cache entry names, 4.7 or later. Either application's prebuilt Windows pack works, and `ctest` then adds the pack's DLL folder to the path of the checks. CI builds OpenCV 4.10.0, the version both applications use, as static libraries of the core, calib3d, objdetect and imgproc modules and the two more they sit on.

The `ONNX` set is compiled only when the `MIKAN_COMMON_ONNXRUNTIME_DIR` cache entry names an ONNX Runtime 1.20 package folder in the layout both applications' setup scripts leave in `deps/onnxruntime`: the headers under `build/native/include` and the library under `runtimes/<platform>/native`. On Windows it is the DirectML package, and the build copies its `onnxruntime.dll` beside each executable, since Windows carries an older one of its own in the system folder. On Linux the folder holds the `libonnxruntime.so.1` link the setup scripts add. The configure step prints whether the set is compiled. With it, the checks ask whether the platform's GPU provider attaches and print the answer, and either answer passes. CI fetches the DirectML package on Windows and the CPU package on Linux, so on its runners, which have no GPU, the check sees the provider fail to attach.

On Windows, with Visual Studio:

```bash
cmake -S . -B build -A x64 -DOpenCV_DIR=D:/Github/git-MikanXR/MikanTrack/deps/opencv/build -DMIKAN_COMMON_ONNXRUNTIME_DIR=D:/Github/git-MikanXR/MikanTrack/deps/onnxruntime
```

```bash
cmake --build build --config RelWithDebInfo --parallel
```

```bash
ctest --test-dir build -C RelWithDebInfo --output-on-failure
```

On Linux, with a C++20 compiler, Ninja, the libjpeg and OpenSSL development packages (`libjpeg-dev` and `libssl-dev` on Ubuntu) and an OpenCV built with the same compiler and C++ runtime:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOpenCV_DIR=<opencv install>/lib/cmake/opencv4 -DMIKAN_COMMON_ONNXRUNTIME_DIR=<application>/deps/onnxruntime
```

```bash
cmake --build build --parallel
```

```bash
ctest --test-dir build --output-on-failure
```

CI builds the Linux shape with g++ against libstdc++ and with clang against libc++.

Each executable runs a few checks that need no hardware. With `--devices` it also lists the cameras the platform's backend enumerates, each with its USB ids:

```bash
build/RelWithDebInfo/MikanCommonStandaloneLean.exe --devices
```

## Formatting

Sources are formatted with clang-format 19.1.x under the `.clang-format` at the repo root, the same file and version MikanXR uses. CI rejects other major versions' output.

```bash
cmake -P cmake/RunClangFormat.cmake -- --check
```

```bash
cmake -P cmake/RunClangFormat.cmake -- --fix
```

## Changing a shared file

A change here reaches an application only when that application moves its pin. A change to a function signature or to the consumer contract above breaks the other application at its next pin move, not before, so say so in the commit that makes it.

A function another set calls carries its set's export macro. MikanXR compiles the sets into separate DLLs, and the standalone build links everything into one executable, so it does not catch a missing macro.

## License

MIT. See [LICENSE](./LICENSE) and [NOTICE.md](./NOTICE.md).
