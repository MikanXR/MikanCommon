# Proposal: switch MikanXR and MikanTrack to MikanCommon

Status: proposed, not approved. Nothing in MikanXR or MikanTrack has been changed. This repo holds the merged files and builds on its own (see the [README](../../README.md)). This document is the plan for the two applications to drop their copies and compile these files instead.

The merged files were built from MikanXR `039d1708` and MikanTrack `66271429`. A change to a moved file in either application after those commits has to be carried into MikanCommon before that application switches.

## What each application takes on

MikanXR's versions were the base of the merge, so MikanXR changes little and MikanTrack picks up MikanXR's fixes.

### MikanXR

- Log timestamps carry three millisecond digits. `[... 12:00:01.7]` becomes `[... 12:00:01.007]`.

- The WMF backend turns UVC auto exposure priority off when it opens a camera, and logs what it found. A camera that was halving its frame rate in dim light holds its rate and raises gain instead.

- `WMFDeviceList` reads USB vendor and product ids through `parseUsbDeviceIds`, which ignores case and does not require the ids at the start of the symbolic link.

- `MikanUtility.dll` gains two exports, `PathUtils::openFileWithDefaultApplication` and `parseUsbDeviceIds`. The client SDK's DLL set and names do not change.

- `WMFVideoFrameProcessor::OnReadSample` opens a `MIKAN_PROFILE_SCOPE` zone, which MikanXR defines empty.

### MikanTrack

- `Logger`: a thread safe stream writes its line once, under its lock, from its own destructor. A supplied callback remains an extra sink beside the console and the log file.

- `StringUtils`: `mbstate_t` is initialized before conversion, and `formatWString` returns 0 for an empty buffer.

- `PathUtils`: gains `getLocalDataDirectory`, `makeStoredProjectPath` and `findRelocatedProjectResource`. `resolveProjectResource` returns an empty path for an empty input, where it used to return the project directory.

- WMF device:
	- A device is opened by its symbolic link, not by the index it held when the list was built, so a camera plugged in or pulled since enumeration no longer opens the wrong device.
	- `addListener` and `removeListener` take a mutex the frame fan-out also holds. `removeListener` returns only once no frame is being delivered to that listener. A listener must not call it from inside `notifyVideoFrameReceived`. `VideoCaptureSystem::CameraSlot` already removes itself only from its destructor.
	- `close` stops the stream, waits for the source reader's flush (up to two seconds), releases the frame processor as the COM object it is, and shuts the media source down, so the same camera can be opened again in the process.
	- A failed `open` logs the stage that failed.

- WMF device manager:
	- `startup` enumerates devices first and succeeds without a hotplug listener. `VideoCaptureSystem::startup` treats a false return as fatal, which now means only an enumeration failure.
	- The hotplug message window is created by the first `update()` and belongs to that thread. `VideoCaptureSystem::update` already pumps it from the thread that owns the manager.
	- The destructor shuts the manager down.

- `WMFVideoFrameProcessor.cpp` includes `MikanProfiler.h` in place of `Profiler.h`.

## MikanXR changes

1. `cmake/ThirdParty.cmake`: declare and fetch MikanCommon beside the existing `dylib` declaration, include `cmake/MikanCommonSources.cmake` from the fetched tree, and print the resolved source directory with `message(STATUS ...)` so a configure log shows whether a build used the pin or a local override.

2. `src/Libraries/MikanUtility/CMakeLists.txt`:
	- append `MIKAN_COMMON_UTILITY_SOURCES` to the library's sources
	- add `MIKAN_COMMON_UTILITY_INCLUDE_DIR` as a `PUBLIC` include directory, so every target that links `MikanUtility` inherits it
	- define `MIKAN_PROJECTS_FOLDER_NAME="MikanXR"` and `MIKAN_FONT_FOLDER_NAME="font"`
	- delete `PathUtils`, `StringUtils` and `MemoryUtils` from `Public/` and `Private/`

3. `src/Libraries/MikanCoreApp/CMakeLists.txt`:
	- append `MIKAN_COMMON_COREAPP_SOURCES` and `MIKAN_COMMON_VIDEO_HEADERS`
	- add `MIKAN_COMMON_COREAPP_INCLUDE_DIR` and `MIKAN_COMMON_VIDEO_INCLUDE_DIR` as `PUBLIC` include directories
	- delete `Logger`, `ThreadUtils`, `WorkerThread`, `IVideoDevice.h`, `IUsbVideoDevice.h` and `IUsbVideoDeviceManager.h` from `Public/` and `Private/`
	- add `Public/MikanProfiler.h` defining `MIKAN_PROFILE_SCOPE(name)` empty

4. `src/Plugins/MikanWMFVideo/CMakeLists.txt`: compile `MIKAN_COMMON_WMFVIDEO_SOURCES` with the local `MikanWMFVideoModule.cpp`, add `MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR`, and delete every other file under `Private/`.

5. Every target that names `MikanCoreApp/Public` or `MikanUtility/Public` by path also links the library, so the `PUBLIC` include directories reach it. A target the build shows to be an exception gets the include variable directly.

6. `tools/GenerateProjectFiles_X64.bat`: when the `MIKAN_COMMON_DIR` environment variable is set, pass `-DFETCHCONTENT_SOURCE_DIR_MIKANCOMMON=%MIKAN_COMMON_DIR%`.

7. Docs:
	- `docs/reference/layout.md` and `modules.md`: the moved files and where they come from
	- `docs/reference/build.md`: the fetch, the pin, the override and how to clear it from a build cache
	- `docs/reference/commands.md`: the override variable
	- `docs/reference/videosources.md`: where the WMF backend lives, the auto exposure behavior
	- `docs/reference/debugging.md`: the timestamp format
	- `docs/plan.md`: the later slices as one item

The moved files leave MikanXR's `FormatCheck`, which globs MikanXR's own `src/`. This repo's format check covers them.

## MikanTrack changes

1. `CMakeLists.txt`:
	- `include(FetchContent)`, the same declare, fetch, include and status line
	- add the four `MIKAN_COMMON_*_SOURCES` lists to the executable
	- replace `src/Video/Interfaces` and `src/Video/WMF` in the include directories with the four `MIKAN_COMMON_*_INCLUDE_DIR` variables, and drop the `VIDEO_IFACE_SRC` and `VIDEO_WMF_SRC` globs
	- define `MIKAN_PROJECTS_FOLDER_NAME="MikanTrack"` and `MIKAN_FONT_FOLDER_NAME="fonts"`

2. Delete the moved files:
	- `src/Utility/`: `Logger`, `PathUtils`, `StringUtils`, `ThreadUtils`, `WorkerThread`, `UsbDeviceIds`, `MemoryUtils.h`
	- `src/Video/Interfaces/`
	- `src/Video/WMF/`

3. `src/Utility/` keeps `Profiler.h`, `SteadyClock`, `StreamingSoftware`, the `easy/` shim and the two export stubs. It gains `MikanProfiler.h`, one line that includes `Profiler.h`.

4. `tools/GenerateProjectFiles_X64.bat`: the same `MIKAN_COMMON_DIR` override.

5. Docs: `NOTICE.md` (the moved rows name MikanCommon), `docs/reference/architecture.md`, `build.md`, `calibration.md` and `debugging.md` where they name the moved paths.

MikanTrack's own `CLAUDE.md` governs work in that repo.

## Order

1. Switch MikanXR through the local override and run its checks.
2. Switch MikanTrack through the local override and run its checks.
3. Publish `MikanXR/MikanCommon`. Both applications then take the commit SHA as their pin.
4. Configure each application once in a clean build directory without the override, to prove the pinned fetch. MikanTrack's existing `build/` is not wiped for this: it holds logs and a layout file.
5. Doc pass in both applications.

Until step 3 neither application builds without the override, so their switch commits and their pin commits land together.

## Verification

MikanXR:

- `MikanCmd.exe -runTests`
- `unit_test_suite_cpp.exe`
- `FormatCheck`
- `INSTALL_CLIENT_SDK` and the `ClientSdkConsumer` build, confirming the SDK's DLL set is unchanged
- Live through `Mikan.exe -automationServer`: open a WMF camera, confirm frames, close it, open it again, and read the auto exposure line in the log

MikanTrack, RelWithDebInfo:

- the self-test batch from `docs/reference/testing.md`, including `--test-automation` and the webcam table test that uses `UsbDeviceIds`
- Live: every configured camera opens and delivers, closes and reopens without a hang, and a camera unplugged and replugged while the app runs is noticed

## Open questions

- Whether MikanXR's `MikanProfiler.h` should map onto easy_profiler. The WMF plugin links no profiler today, so the empty macro loses nothing. Mapping it means the plugin links easy_profiler.

- Whether the standalone check stays a single executable with a few assertions or grows into this repo's unit tests. MikanXR's and MikanTrack's own tests cover the moved code today.

## Later slices

Each needs the same file-by-file merge before it moves:

- Math: `MathUtility` (identical), `MathGLM` and `Transform.h` (a few lines apart). `MathMikan` stays in each application, because it is written against that application's own vector types.
- Automation: `AutomationProtocol` (identical), `AutomationSocket`, `tools/automate.py`
- OpenCV glue: `OpenCVFwd.h`, `MathOpenCV` (identical)
- `FrameTimer` (identical)
- Calibration pattern finders, `CameraMath` and `MonoLensDistortionCalibrator`, which have diverged by a hundred lines or more each and need reconciling first
