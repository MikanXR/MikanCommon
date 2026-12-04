# Proposal: switch MikanXR and MikanTrack to MikanCommon

Status: carried out. Both applications have dropped their copies and compile these files from this repo, pinned at `2900a637`. Each slice moved the pin in both:

- the first switch, at `491de05e`: [MikanXR/MikanXR#143](https://github.com/MikanXR/MikanXR/pull/143) and [MikanXR/MikanTrack#32](https://github.com/MikanXR/MikanTrack/pull/32)
- the [math slice](#math-slice), at `1d709f03`: [MikanXR/MikanXR#149](https://github.com/MikanXR/MikanXR/pull/149) and [MikanXR/MikanTrack#34](https://github.com/MikanXR/MikanTrack/pull/34)
- the [profiler slice](#profiler-slice), at `294d37bd`: [MikanXR/MikanXR#152](https://github.com/MikanXR/MikanXR/pull/152) and [MikanXR/MikanTrack#35](https://github.com/MikanXR/MikanTrack/pull/35)
- the [FrameTimer slice](#frametimer-slice), at `319975ec`: [MikanXR/MikanXR#153](https://github.com/MikanXR/MikanXR/pull/153) and [MikanXR/MikanTrack#36](https://github.com/MikanXR/MikanTrack/pull/36)
- the [Automation slice](#automation-slice), at `b0187f18`: [MikanXR/MikanXR#154](https://github.com/MikanXR/MikanXR/pull/154) and [MikanXR/MikanTrack#37](https://github.com/MikanXR/MikanTrack/pull/37)
- the [OpenCV glue slice](#opencv-glue-slice), at `c7d851da`: [MikanXR/MikanXR#156](https://github.com/MikanXR/MikanXR/pull/156) and [MikanXR/MikanTrack#38](https://github.com/MikanXR/MikanTrack/pull/38)
- the [CameraMath slice](#cameramath-slice), at `2e33feed`: [MikanXR/MikanXR#157](https://github.com/MikanXR/MikanXR/pull/157) and [MikanXR/MikanTrack#39](https://github.com/MikanXR/MikanTrack/pull/39)
- the [pattern finders slice](#pattern-finders-slice), at `486789d9`: [MikanXR/MikanXR#158](https://github.com/MikanXR/MikanXR/pull/158) and [MikanXR/MikanTrack#40](https://github.com/MikanXR/MikanTrack/pull/40)
- the [lens calibrator slice](#lens-calibrator-slice), at `2900a637`: [MikanXR/MikanXR#159](https://github.com/MikanXR/MikanXR/pull/159) and [MikanXR/MikanTrack#41](https://github.com/MikanXR/MikanTrack/pull/41)

All eighteen are merged, and no source the two applications duplicated is left to move. The sections below are the plan as written, corrected where the work went differently. [Still open](#still-open) lists what was not checked.

The merged files were built from MikanXR `039d1708` and MikanTrack `66271429`, then brought level with MikanXR `8b51de56`. MikanTrack had no changes to carry at that point. A change to a moved file in either application after those commits has to be carried into MikanCommon before that application switches.

## What each application takes on

MikanXR's versions were the base of the merge, so MikanXR changes little and MikanTrack picks up MikanXR's fixes.

### MikanXR

- Log timestamps carry three millisecond digits. `[... 12:00:01.7]` becomes `[... 12:00:01.007]`.

- The WMF backend turns UVC auto exposure priority off when it opens a camera, and logs what it found. A camera that was halving its frame rate in dim light holds its rate and raises gain instead.

- `WMFDeviceList` reads USB vendor and product ids through `parseUsbDeviceIds`, which ignores case and does not require the ids at the start of the symbolic link.

- `MikanUtility.dll` gains one export, `parseUsbDeviceIds`. The client SDK's DLL set and names do not change.

- `WMFVideoFrameProcessor::OnReadSample` opens a `MIKAN_PROFILE_SCOPE` zone, `Camera sample`. MikanXR defined the macro empty at the first switch, and the zone records through Tracy since the [profiler slice](#profiler-slice).

### MikanTrack

- `Logger`: a thread safe stream writes its line once, under its lock, from its own destructor. A supplied callback remains an extra sink beside the console and the log file.

- `StringUtils`: `mbstate_t` is initialized before conversion, and `formatWString` returns 0 for an empty buffer. It gains `copyString` and `compareIgnoreCase`.

- `PathUtils`: gains `getLocalDataDirectory`, `makeStoredProjectPath` and `findRelocatedProjectResource`. `resolveProjectResource` returns an empty path for an empty input, where it used to return the project directory. `openFileWithDefaultApplication` moves to `OSUtils`, which also brings `openUrl`, the command line launchers and the thread safe calendar time calls.

- WMF device:
	- A device is opened by its symbolic link, not by the index it held when the list was built, so a camera plugged in or pulled since enumeration no longer opens the wrong device.
	- `addListener` and `removeListener` take a mutex the frame fan-out also holds. `removeListener` returns only once no frame is being delivered to that listener. A listener must not call it from inside `notifyVideoFrameReceived`. `VideoCaptureSystem::CameraSlot` already removes itself only from its destructor.
	- `close` stops the stream, waits for the source reader's flush (up to two seconds), releases the frame processor as the COM object it is, and shuts the media source down, so the same camera can be opened again in the process.
	- A failed `open` logs the stage that failed.
	- The frame processor holds a mutex through each sample callback, and `dispose` takes it before it lets go of the listener and the reader. A callback still running after a flush that timed out can no longer outlive them.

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
	- delete `OSUtils`, `PathUtils`, `StringUtils` and `MemoryUtils` from `Public/` and `Private/`

3. `src/Libraries/MikanCoreApp/CMakeLists.txt`:
	- append `MIKAN_COMMON_COREAPP_SOURCES` and `MIKAN_COMMON_VIDEO_HEADERS`
	- add `MIKAN_COMMON_COREAPP_INCLUDE_DIR` and `MIKAN_COMMON_VIDEO_INCLUDE_DIR` as `PUBLIC` include directories
	- delete `Logger`, `ThreadUtils`, `WorkerThread`, `IVideoDevice.h`, `IUsbVideoDevice.h` and `IUsbVideoDeviceManager.h` from `Public/` and `Private/`
	- add `Public/MikanProfiler.h` defining `MIKAN_PROFILE_SCOPE(name)` empty

4. `src/Plugins/MikanWMFVideo/CMakeLists.txt`: compile `MIKAN_COMMON_WMFVIDEO_SOURCES` with the local `MikanWMFVideoModule.cpp`, add `MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR`, and delete every other file under `Private/`.

5. `src/Plugins/MikanV4L2Video/CMakeLists.txt`: the same for `MIKAN_COMMON_V4L2VIDEO_SOURCES` and the local `MikanV4L2VideoModule.cpp`. The plugin keeps its own `find_package(JPEG REQUIRED)`.

6. Every target that names `MikanCoreApp/Public` or `MikanUtility/Public` by path also links the library, so the `PUBLIC` include directories reach it. No target turned out to be an exception. The unit tests name their V4L2 files through `MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR`.

7. `tools/GenerateProjectFiles_X64.bat`: when the `MIKAN_COMMON_DIR` environment variable is set, pass `-DFETCHCONTENT_SOURCE_DIR_MIKANCOMMON=%MIKAN_COMMON_DIR%`. The Linux configure path gets the same override.

8. Docs:
	- `docs/reference/layout.md` and `modules.md`: the moved files and where they come from
	- `docs/reference/build.md`: the fetch, the pin, the override and how to clear it from a build cache
	- `docs/reference/commands.md`: the override variable
	- `docs/reference/videosources.md`: where the WMF and V4L2 backends live, the auto exposure behavior
	- `docs/reference/debugging.md`: the timestamp format
	- `docs/plan.md`: the later slices as one item

The moved files leave MikanXR's `FormatCheck`, which globs MikanXR's own `src/`. This repo's format check covers them.

## MikanTrack changes

1. `CMakeLists.txt`:
	- `include(FetchContent)`, the same declare, fetch, include and status line
	- raise `cmake_minimum_required` from 3.15 to 3.21, which this repo's `CMakeLists.txt` needs when it is fetched
	- add the four `MIKAN_COMMON_*_SOURCES` lists to the executable
	- replace `src/Video/Interfaces` and `src/Video/WMF` in the include directories with the four `MIKAN_COMMON_*_INCLUDE_DIR` variables, and drop the `VIDEO_IFACE_SRC` and `VIDEO_WMF_SRC` globs
	- define `MIKAN_PROJECTS_FOLDER_NAME="MikanTrack"` and `MIKAN_FONT_FOLDER_NAME="fonts"`

2. Delete the moved files:
	- `src/Utility/`: `Logger`, `PathUtils`, `StringUtils`, `ThreadUtils`, `WorkerThread`, `UsbDeviceIds`, `MemoryUtils.h`
	- `src/Video/Interfaces/`
	- `src/Video/WMF/`

3. `src/Utility/` keeps `Profiler.h`, `SteadyClock`, `StreamingSoftware`, the `easy/` shim and the two export stubs. It gains `MikanProfiler.h`, one line that includes `Profiler.h`.

4. `src/Calibration/PatternExport.cpp` calls `OSUtils::openFileWithDefaultApplication` in place of the `PathUtils` function.

5. `tools/GenerateProjectFiles_X64.bat`: the same `MIKAN_COMMON_DIR` override.

6. Docs: `NOTICE.md` (the moved rows name MikanCommon), `docs/reference/architecture.md`, `build.md`, `calibration.md` and `debugging.md` where they name the moved paths.

MikanTrack's own `CLAUDE.md` governs work in that repo.

## MikanTrack's Linux port

This repo builds on Linux, so the port starts from shared code for the pieces below. The port itself is MikanTrack's own work and is not planned here.

What MikanCommon supplies on Linux:

- The `V4L2VIDEO` set, the counterpart of `WMFVIDEO` behind the same `IUsbVideoDevice` and `IUsbVideoDeviceManager` interfaces. `VideoCaptureSystem` subclasses the WMF manager by name today, and would pick the manager per platform. The set needs libjpeg.

- The POSIX branches of `PathUtils`, `StringUtils`, `OSUtils`, `ThreadUtils`, `Logger` and `AutomationSocket`, which MikanXR already runs on Linux.

- `HashUtils`, for the SHA256 of a loaded avatar, which MikanTrack computed through bcrypt alone. It links OpenSSL's libcrypto on Linux.

- USB vendor and product ids for a V4L2 device. `parseUsbDeviceIds` reads them from sysfs for a video node's path, so `WebcamIntrinsicsTable` matches a camera on Linux through the call it already makes.

- `MikanProfiler.h`. This repo's CI compiles it with the Tracy client on Linux, under gcc and under clang with libc++, in the automatic lifetime MikanTrack uses.

What it does not supply:

- A UDP socket. MikanTrack's `UdpSocket` already carries POSIX branches.

MikanTrack's export stubs define the macros empty, which is correct for an executable on Linux as it is on Windows.

## Order

The plan had each application switch through the local override before this repo was published. This repo was published first, so each application took the pin directly:

1. Publish `MikanXR/MikanCommon` and merge the Linux pass.
2. Switch MikanXR on the pin and run its checks.
3. Switch MikanTrack on the pin and run its checks.

Each application's existing build tree was reconfigured in place and fetched the pin with no override, which is the pinned fetch proven. MikanTrack's `build/` was not wiped: it holds logs and a layout file.

## Verification

MikanXR:

- `MikanCmd.exe -runTests`
- `unit_test_suite_cpp.exe`
- `FormatCheck`
- `INSTALL_CLIENT_SDK` and the `ClientSdkConsumer` build, confirming the SDK's DLL set is unchanged
- The `build-linux` CI job, which compiles the V4L2 plugin from the shared set and runs both test suites on Linux
- Live through `Mikan.exe -automationServer`: open a WMF camera, confirm frames, close it, open it again, and read the auto exposure line in the log

MikanTrack, RelWithDebInfo:

- the self-test batch from `docs/reference/testing.md`, including `--test-automation` and the webcam table test that uses `UsbDeviceIds`
- Live: every configured camera opens and delivers, closes and reopens without a hang, and a camera unplugged and replugged while the app runs is noticed

## Math slice

The `MATH` set holds `MathUtility`, `MathGLM` and `Transform.h`. MikanXR's files were the base, and `glm_shortest_arc` came from MikanTrack.

MikanXR:

- `src/Libraries/MikanMath/CMakeLists.txt` appends `MIKAN_COMMON_MATH_SOURCES` and adds `MIKAN_COMMON_MATH_INCLUDE_DIR` as a `PUBLIC` include directory
- delete `MathUtility`, `MathGLM` and `Transform.h` from `MikanMath`, which keeps `MathMikan`, `SphericalHarmonics` and its export header
- `MikanMath.dll` gains one export, `glm_shortest_arc`. The library is not part of the client SDK.

MikanTrack:

- add `MIKAN_COMMON_MATH_SOURCES` and `MIKAN_COMMON_MATH_INCLUDE_DIR` to `CMakeLists.txt`
- delete `MathUtility`, `MathGLM`, `Transform.h` and the unused `MathMikan` from `src/Math`, which keeps `MathTypeConversion`, the plain-struct type headers and its export header
- a default `GlmTransform` takes an identity rotation and an identity matrix, where MikanTrack's copy left both unset. Its switch runs `--replay-verify` before and after for that reason.

## Profiler slice

`MikanProfiler.h` joins the `COREAPP` set. It is MikanXR's header, with `MIKAN_PROFILE_STARTUP` and `MIKAN_PROFILE_SHUTDOWN` empty unless the Tracy client was built with `TRACY_MANUAL_LIFETIME` and `TRACY_DELAYED_INIT`. The capture backends no longer ask their consumer for the header.

MikanXR:

- delete `src/Libraries/MikanCoreApp/Public/MikanProfiler.h`. Its includers find the shared header through `MikanCoreApp`'s `PUBLIC` include directory.

MikanTrack:

- the compile definition `MIKANTRACK_TRACY` becomes `MIKAN_TRACY`. The CMake option keeps its name.
- delete `src/Utility/Profiler.h` and `src/Utility/MikanProfiler.h`, and include `MikanProfiler.h` in the 22 files that included `Profiler.h`
- `src/Render/ProfilerGpu.h` tests `MIKAN_TRACY`

A missed rename in MikanTrack compiles and records nothing, so each switch was checked against a Tracy capture and not against the build alone. A capture from each application on Windows holds its CPU zones, its GPU zones and the capture backend's `Camera sample`. MikanTrack also configures and builds with its Tracy option off, where every macro is empty.

The GPU zone headers stay in each application. MikanXR's is tied to its renderer and to the one GL context that owns its timer queries, and MikanTrack's to glew.

## FrameTimer slice

`FrameTimer` opens the `APP` set, the application layer: files compiled into the application itself, with no export macro. The two copies were the same file, so it moved unchanged. The timer sleeps for the whole milliseconds left before a frame's deadline, so a frame can end up to a millisecond early while the deadlines keep the full interval. The standalone check allows for that.

MikanXR:

- `src/Editor/CMakeLists.txt` appends `MIKAN_COMMON_APP_SOURCES` to the editor's sources and `MIKAN_COMMON_APP_INCLUDE_DIR` to its include directories
- delete `FrameTimer` from `src/Editor/AppCore`

MikanTrack:

- add `MIKAN_COMMON_APP_SOURCES` and `MIKAN_COMMON_APP_INCLUDE_DIR` to `CMakeLists.txt`
- delete `FrameTimer` from `src/App`

Each switch compared the main loop's frame time in a Tracy capture before and after, since the timer is the loop's frame cap. MikanXR's median frame time sat at the 11 ms cap in both captures. MikanTrack's loop is held by the 60 Hz buffer swap on the machine that was used, so its captures show the loop unchanged at 16.7 ms and not the cap at work. The standalone check covers the timer itself.

## Automation slice

`AutomationProtocol` and `AutomationSocket` join the `APP` set. The protocol files were the same code. The socket is MikanXR's, which has the POSIX branch, the bind scope, the channel name on its log lines and the client's address, plus two things from MikanTrack:

- port 0 binds an ephemeral port, read back with `getBoundPort`
- on Windows the socket starts and stops Winsock for itself, so it no longer counts on another library having done so

MikanXR:

- delete `AutomationSocket` from `src/Editor/Interprocess` and `AutomationProtocol` from `src/Editor/Server`
- the unity skip names `MIKAN_COMMON_APP_NO_UNITY_SOURCES`

MikanTrack:

- delete `AutomationSocket` and `AutomationProtocol` from `src/Automation`, which keeps `AutomationServer`
- its log lines gain the `Automation:` label and the client's address

Neither application edits a caller: the constructor's added parameters are defaulted, and the default scope is loopback.

Each switch drove the running application through its own `tools/automate.py`, including a quoted argument and `app quit`, whose acknowledgement has to arrive before the socket closes. MikanXR's log shows the command channel on loopback and its ARKit debug channel on all interfaces, so both kept their scopes. MikanTrack's `--test-automation` runs its server on an ephemeral port. MikanXR's Linux CI is the socket's POSIX branch inside the editor.

Deleting sources from a unity build moves the batch boundaries. In MikanXR that left two headers without the `<atomic>` an earlier file in their old batch had included for them, which gcc rejected and MSVC did not. Both headers now include it themselves.

## OpenCV glue slice

A new `OPENCV` set holds `OpenCVFwd.h`, `MathOpenCV` and `MathTypeConversion`. The first two were the same file in both applications. `MathTypeConversion` differed only by MikanXR's three VR device pose converters, which stay in MikanXR in a file of their own.

`MathTypeConversion` names the Mikan math types, which each application defines for itself: MikanXR's are its client API types and MikanTrack's are plain structs. The set takes them from the application's include path, as the other sets take their export headers. The matrix types are read through a cast to a column-major array, so the shared file asserts their size at compile time, and their storage order is a stated part of the contract.

It is the first set that links OpenCV. The standalone build takes an OpenCV from `OpenCV_DIR`, and CI builds 4.10.0's core module from source for each job, so the libc++ job links an OpenCV built on libc++.

MikanXR:

- `src/Editor/CMakeLists.txt` appends `MIKAN_COMMON_OPENCV_SOURCES` to the editor's sources and `MIKAN_COMMON_OPENCV_INCLUDE_DIR` to its include directories
- delete `OpenCVFwd.h` and `MathOpenCV` from `src/Editor/OpenCV`, and `MathTypeConversion` from `src/Editor/Math`
- the VR device pose converters move to `src/Editor/Math/VRDeviceTypeConversion`, and their callers include it

MikanTrack:

- add `MIKAN_COMMON_OPENCV_SOURCES` and `MIKAN_COMMON_OPENCV_INCLUDE_DIR` to `CMakeLists.txt`
- delete `OpenCVFwd.h` and `MathOpenCV` from `src/Calibration`, and `MathTypeConversion` from `src/Math`, which keeps the Mikan type headers

The converters moved as they were. Two oddities are left alone: `OpenCVFwd.h` declares `Rvecd` as a float matrix, which nothing uses, and one overload named `MikanMatrix4x3d_to_cv_mat34d` converts the other way.

Both applications build with the size assertions, so MikanXR's reflected matrix types and MikanTrack's plain ones are the size of the arrays the converters read. Their field order was compared by reading the two headers. MikanXR's calibration tests and MikanTrack's Charuco and extrinsics self-tests run on the shared converters. No replayed stage in MikanTrack uses them, so no recording was replayed.

A core-only OpenCV still configures its bundled image and model format libraries and exports a target for each without building it, and the installed package then fails to load. CI's build names those libraries off.

This repo's `CMakeLists.txt` asks for CMake 3.22 since this slice, for the test property that puts a prebuilt OpenCV's DLL folder on the checks' path. The line runs in any project that fetches the repo, so 3.22 is also what an application needs to configure.

Deleting sources moved MikanXR's unity batches again. One header had been relying on an earlier file in its batch to declare a class it names, which gcc rejected. It now declares the class itself.

## CameraMath slice

The calibration layer is the last duplicated code, and it moves in two slices. This is the first: `CameraMath`, which the pattern finders and the lens calibrator both sit on. It joins the `OPENCV` set, which now also needs OpenCV's `calib3d` module and the `COREAPP` include folder.

The two copies had each fixed things the other had not, so the merged file is neither. Functions that were the same on both sides, or existed on one side with no application types, move as they were. Where the bodies differed:

- The lens solve is MikanTrack's. It holds k6 at zero, since a free k6 produced fields of view of 180 and 8.6 degrees with sub-pixel error. It pairs each detected corner with its object point by id, where MikanXR's gave every view the whole board. It refuses a solve whose horizontal field of view is outside 20 to 160 degrees. MikanXR's lens calibration changes behavior with it.

- `createDefautMonoIntrinsics` is MikanXR's. MikanTrack's wrote the principal point into the x2 and y2 fields of a column-major matrix that holds it in z0 and z1.

- The OpenGL projection is MikanXR's, which flips the principal point's pixel row. MikanTrack's did not, and nothing there called it.

Two MikanXR functions took its ECS components and had no callers, `computeOpenCVCameraExtrinsicMatrix` and `computeOpenCVCameraRectification`. They do not move, and MikanXR deletes them.

MikanXR:

- delete `CameraMath` from `src/Editor/Math`
- its lens calibrator clears its corner id list on reset, which the id pairing now depends on

MikanTrack:

- delete `CameraMath` from `src/Calibration`

The standalone check solves a synthetic lens from whole boards, from partial boards and with one corrupted view, recovers known poses through both pose solves, and pins the default intrinsics' layout and the projection's row flip.

One fix went in beyond the merge. The lens solve caught `cv::Exception*`, and OpenCV throws by value, so the handler never matched and an OpenCV error in the solve ended the process in both applications. It now catches by reference, with the initial guess inside the same try, since `initCameraMatrix2D` throws too. The standalone check feeds it a board that is not flat and expects a failure.

MikanTrack's switch replayed a recorded intrinsics capture through `--replay-intrinsics` before and after, with the same solve and a byte-identical capture set. MikanXR's switch ran its calibration, marker alignment and file video source tests, which call these functions, and the editor to its Compositor stage. MikanXR's lens calibration stage was not run with a camera and a board, so the behavior change there is covered by the standalone check and not by a run of the stage.

MikanXR's unity batches moved again. Six editor sources had been calling `memcpy` and its relatives without `<cstring>`, which gcc rejected for the first one it reached. All six include it now.

## Pattern finders slice

The four calibration pattern finders move into a new `CALIBRATION` set, which needs OpenCV's `objdetect` and `imgproc` modules on top of what `OPENCV` needs.

MikanTrack's finders are the base, since they hold no application types: a finder is built from a frame size and handed a grayscale frame and a lens. MikanXR's took its distortion view, read the lens from its video source, found their marker or board through the project, and drew themselves. Those three jobs stay in MikanXR, in a wrapper class around a shared finder.

Detection work each side had alone is in the shared finders:

- from MikanXR, the ArUco finder solves its pose with the square marker solve, which refuses an ambiguous pose, and can solve a marker's pose from a still image
- from MikanXR, the ChArUco finder can be set to accept a board seen in part, when its corners reach across half of the board both ways. The default is the whole board, which MikanTrack's lens calibration depends on.
- from MikanTrack, the chessboard finder for phone screens, as it was. Nothing in MikanXR built a chessboard finder.
- from MikanTrack, the ChArUco bounding quad as a minimum area rectangle, which is right for a partial board

The two pattern enums, defined by both applications with the same values, have one definition in `CalibrationPatternTypes.h`, which includes nothing of OpenCV.

MikanXR:

- `ProjectConfigConstants.h` takes the enums from the shared header
- delete the four finders from `src/Editor/Calibration`
- a new `VideoFramePatternFinder` wraps a shared finder with the editor's frame and lens feed, its drawing, and its marker and board lookups, and the calibrators and stages that used a finder use it

MikanTrack:

- delete the four finders from `src/Calibration`

The standalone check renders boards and markers with OpenCV and runs each finder on them. One thing it turned up about OpenCV: the square marker solve has no stable answer for a square exactly parallel to the image plane, where it returns the right position with a wrong rotation. A rendered image can be exactly that, and a camera's never is, so the check draws its markers through a tilted pose.

MikanXR's wrapper reads the frame size from its view each time it is asked, as MikanXR's finders did, because a view learns its size from the first frame it processes. The frame size a shared finder is built with is not read by the finders themselves.

The bounding quad of a whole ChArUco board is the one difference in what MikanXR shows: it comes from the minimum area rectangle where MikanXR's finder took four fixed corners.

MikanTrack's switch replayed a recorded intrinsics capture through `--replay-intrinsics` before and after, with the same log and a byte-identical capture set, and its self-tests pass on both sides of it. MikanXR's switch ran its partial board, tracker pose, hand-eye and marker alignment tests, and the editor to its lens calibration stage on a file video source, where the stage waited for a board with no error logged. No finder was run against a camera with a printed board or marker in either application, and MikanXR's overlay drawing was not looked at on screen.

## Lens calibrator slice

`MonoLensDistortionCalibrator` joins the `CALIBRATION` set. It is the last source the two applications duplicated.

The shared class is MikanTrack's, which holds no application types: it is built from a frame size and a pattern description, and is handed each grayscale frame with its sequence number and capture time. It captures a pattern once it is held still in a new place, asks for tilted views once its quota of flat ones is full, solves on a thread of its own, drops the views that do not fit the rest and asks for their replacements, and writes the capture set as JSON. MikanXR's class captured on a key press and had none of that.

Writing the capture set brings nlohmann json into the set's contract. Both applications vendor it, at different releases, so the standalone build fetches both and gives each shape its own, as it does for GLM.

Two changes went in with the move:

- The reset now waits for its solve. It set the worker thread's pointer to null without joining it, so a reset after a failed solve left the thread object behind, and a reset during a solve left the worker writing the state the reset had cleared. Neither application offers a reset while a solve runs, so the wait returns at once.

- A read of the captured views' bounding quads, which MikanXR draws as outlines of the boards taken so far.

MikanXR:

- delete `MonoLensDistortionCalibrator` from `src/Editor/Calibration`
- `AppStage_MonoLensCalibration` holds the shared class, builds its pattern description from the project's marker settings, and hands it each frame the distortion view reads
- the stage captures automatically only. Capture on SPACE, the `capture` command, the `get_image_point_stability` command and the `image_point_stability_changed` event go.
- the stage asks for 10 pixels of movement between captures, the shared default, where it asked for 100
- the stage's panel shows the captured and tilted counts, how still the board is held, the prompt for a tilted view and the number of views dropped

MikanTrack:

- delete `MonoLensDistortionCalibrator` from `src/Calibration`

The standalone check draws a ChArUco board through a pinhole lens at twelve poses and feeds the frames to a calibrator: the hold-still gate, a repeated frame, a jump and a step back in frame time, the separation between captures, the tilt quota, the solve against the lens the frames were drawn with, the capture set file, and a reset. A second calibrator is given one view bent as no lens would bend it, which the solve drops, and the replacement completes the set.

The two applications vendor different nlohmann json releases, 3.11.3 in MikanXR and 3.12.0 in MikanTrack, which the plan had taken to be one.

MikanTrack's switch replayed a recorded intrinsics capture through `--replay-intrinsics` before and after, with the same log and a byte-identical capture set, and its self-tests pass on both sides of it. MikanXR's switch ran its test suites and the editor to its lens calibration stage on a file video source with no board in view: the stage reached its capture state, answered the commands it kept and refused the ones it lost. No capture, tilt prompt, dropped view or solve was seen in that stage.

One thing turned up in MikanXR's stage and was left: its restart turns grayscale undistortion back on, and the capture state it returns to asserts that it is off. The shared calibrator is handed the raw buffer either way, so only the assert is wrong. It is an item in MikanXR's `plan.md`.

## ONNX providers slice

A new `ONNX` set holds `OnnxProviders`, the GPU execution provider each application's ONNX Runtime sessions try first, and `CudaDriverUtils` joins the `UTILITY` set. The two applications each wrapped ONNX Runtime in an `OnnxSession` class, and the classes stay in each application: their model metadata, run calls and thread rules differ. What moved is the provider choice, which MikanTrack's Linux port needed and which MikanXR already had for Linux.

- From MikanXR, the CUDA branch as it was: the driver version check before anything else, since the provider library crashes as it loads under no driver, the preload of the NVIDIA libraries beside the ONNX Runtime library, and the arena and convolution search options a small card needs. Also the probe that reports whether the provider attaches.

- From MikanTrack, the DirectML branch: the adapter DXGI ranks first for high performance, through `SessionOptionsAppendExecutionProvider_DML2`, with memory pattern optimization off and sequential execution. The adapter's name is logged once per process, and the once-only guard is safe for an application that makes sessions on more than one thread.

`appendGpuProvider` throws on any failure and leaves the CPU session to the caller, which is how both applications already fell back. The set compiles into the application, as `APP` does, and needs the DirectML package of ONNX Runtime on Windows.

MikanXR, when it takes the pin:

- delete `CudaDriverUtils` from `src/Libraries/MikanUtility`, which now compiles it from the `UTILITY` set
- `MikanOnnx` compiles the `ONNX` set, includes its folder, links `MIKAN_COMMON_ONNX_LIBS`, and its `OnnxSession` calls `OnnxProviders::appendGpuProvider` and `getGpuProviderName` in place of its own two branches. `OnnxSession::isGpuProviderAvailable` and `getGpuProviderName` forward to the shared functions, or their callers call them directly.
- its DirectML sessions move from adapter 0 to the high-performance adapter, which on a hybrid-GPU laptop is the discrete GPU where adapter 0 was the integrated one

MikanTrack:

- `OnnxSession` calls the shared functions, and on Linux tries CUDA for a `"gpu"` session where it used the CPU alone, falling back to the CPU with the reason logged
- `InitialSetup.sh --cuda` takes the GPU package of ONNX Runtime and the NVIDIA libraries, as MikanXR's does. Without it the CPU package stays, and every session falls back.

The standalone build compiles the set when `MIKAN_COMMON_ONNXRUNTIME_DIR` names an ONNX Runtime package, and checks that the provider is the platform's and that the probe returns. CI fetches the DirectML package on Windows and the CPU package on Linux. Its runners have no GPU, so the check sees the provider fail to attach.

MikanTrack's switch ran its self-tests on Windows, where its sessions stayed on DirectML on the same adapter, and on Linux against both packages. On a GTX 1060 under the CUDA provider, `--test-posemodel` ran RTMPose in 6.7 ms and the 369 MB RTMW3D whole-body model in 49 ms, against 16.3 ms and 207 ms on the CPU provider, with about 860 MB of device memory in use. MikanXR's switch has not been made.

## Still open

- The shared V4L2 backend has opened one camera, a C920 in its MJPG and YUY2 modes, in MikanXR on Linux. No other camera has been tried.
- MikanTrack hotplug: no camera was unplugged and replugged while the app ran.
- MikanTrack's release configuration under Visual Studio 2026 has not been built. A configure with Tracy off builds under Visual Studio 2022.
- No Tracy capture has been taken from a Linux build of either application. MikanXR's Linux CI builds with Tracy off.
- MikanXR's ARKit debug channel has not carried a phone's connection over the shared socket. Only its listen scope was confirmed.
- MikanXR's lens calibration stage has run once with a board since it took the shared calibrator: on Linux, a C920 at 1024 by 576 captured its twelve boards and solved to a 69.6 degree horizontal field of view, against the 70.4 the camera is rated at, with no view dropped, and its captured outlines and tilt prompt worked. The stage has not been run on Windows, and a solve that drops a view has not been seen in it. The run also showed a fault that predates the switch: the stage finds no board until its preview is set to grayscale, because MikanXR's distortion view filled the grayscale buffer only in that display mode. The view now fills it in every mode, and a capture in the color preview has not been seen since. MikanTrack's intrinsics wizard has not been run on a live camera since its switch.
- Of the shared pattern finders, only the ChArUco finder has been run against a camera, in the lens calibration run above. The ArUco and chessboard finders have not. MikanXR's ChArUco overlay was seen working in that run, and its ArUco overlay has not been looked at since `VideoFramePatternFinder` took over drawing them.
- The auto exposure turn-off was seen only on cameras that already had the control off.
- The sysfs read of a V4L2 device's USB ids has run on two cameras, a C920 and a laptop's built-in webcam, through the standalone check's `--devices` pass. Neither application has matched a camera through it yet.

## Open questions

- Whether the standalone check stays a single executable with a few assertions or grows into this repo's unit tests. MikanXR's and MikanTrack's own tests cover the moved code today.

## Later slices

No slice is left. Not planned to move:

- `CVVideoFrameProcessor` stays in each application. The two share a name and little else: MikanXR's is a set of buffers its distortion view drives, and MikanTrack's owns its undistortion maps and builds them from intrinsics.

- `tools/automate.py` stays in each application. The two copies differ only in the application's name, its port and its launch hint, and a shared copy would sit in the fetched tree under `build/_deps`, where a tool cannot count on finding it before the first configure.

- Each application's `AutomationServer`, which holds its own command namespaces.

- `CrashHandler` stays in MikanXR. It writes minidumps through dbghelp on Windows and Breakpad on Linux. MikanTrack has no crash handler, so moving it would add a Breakpad dependency with no second consumer.

- `HttpDownloader` and `DirectoryWatcher` have Windows and POSIX implementations in MikanXR, and MikanTrack uses neither. `HashUtils` was in this list until MikanTrack's Linux port needed a SHA256 off Windows, and it moved then.
