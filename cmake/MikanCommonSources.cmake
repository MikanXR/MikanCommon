# MikanCommonSources.cmake
#
# The shared source sets, as variables for a consuming project. MikanCommon
# builds no library of its own: each application compiles these files into its
# own targets, with its own export headers and definitions.
#
# Per set <SET> in UTILITY, COREAPP, MATH, APP, OPENCV, CALIBRATION, VIDEO, WMFVIDEO,
# V4L2VIDEO, AVFVIDEO, ONNX:
#   MIKAN_COMMON_<SET>_INCLUDE_DIR   the folder its headers are included from
#   MIKAN_COMMON_<SET>_HEADERS       its headers
#   MIKAN_COMMON_<SET>_SOURCES       its headers and sources, for add_library/add_executable
#
# MIKAN_COMMON_APP_NO_UNITY_SOURCES names the APP sources a unity build compiles on
# their own.
# MIKAN_COMMON_UTILITY_LIBS names what the UTILITY set links: a system library
# on Windows, and an imported target and the dynamic loader elsewhere.
# MIKAN_COMMON_WMFVIDEO_LIBS names the system libraries the WMF backend links.
# MIKAN_COMMON_V4L2VIDEO_LIBS names the imported target the V4L2 backend links.
# MIKAN_COMMON_AVFVIDEO_LIBS names the system frameworks the AVFoundation backend links.
# MIKAN_COMMON_AVFVIDEO_OBJCXX_SOURCES names its Objective-C++ sources.
# MIKAN_COMMON_ONNX_LIBS names the system library the ONNX set links: dxgi on
# Windows and the dynamic loader elsewhere.
#
# Every set is defined on every platform. A consumer compiles WMFVIDEO on
# Windows, V4L2VIDEO on Linux and AVFVIDEO on macOS, and the other sets on all
# three. MIKAN_COMMON_UTILITY_LIBS and MIKAN_COMMON_ONNX_LIBS are the variables
# whose values differ by platform.
#
# What the consuming target supplies:
#   UTILITY    MikanUtilityExport.h on the include path, and the definitions
#              MIKAN_PROJECTS_FOLDER_NAME and MIKAN_FONT_FOLDER_NAME (quoted strings).
#              It links MIKAN_COMMON_UTILITY_LIBS, which off Windows needs
#              find_package(OpenSSL REQUIRED) first: HashUtils hashes through
#              libcrypto there.
#   COREAPP    MikanCoreAppExport.h on the include path. For profiler zones, the
#              definition MIKAN_TRACY, the public folder of Tracy v0.15.0 on the
#              include path, and the Tracy client linked or compiled in. Without
#              MIKAN_TRACY the profiler macros are empty and need nothing.
#   MATH       MikanMathExport.h and GLM on the include path, and GLM_ENABLE_EXPERIMENTAL
#              defined where the consumer's GLM requires it for the gtx headers
#   APP        the COREAPP include folder, and on Windows ws2_32, which MSVC links
#              from a pragma in the source. A unity build sets
#              SKIP_UNITY_BUILD_INCLUSION on MIKAN_COMMON_APP_NO_UNITY_SOURCES. The
#              set compiles into the application itself, an executable or the
#              library that holds its main loop, and exports nothing.
#   OPENCV     OpenCV 4.7 or later on the include path with its core and calib3d
#              modules linked, GLM, the MATH and COREAPP include folders, and the
#              application's own MikanMathTypes.h, MikanVideoSourceTypes.h and
#              MikanCameraTypes.h on the include path. Those define the Mikan
#              types the converters and the camera math name:
#              the vector, quaternion, rotator, transform, distortion and
#              intrinsics types by their fields, and the matrix types as
#              column-major arrays of their component type. Like APP, the set compiles into the application
#              itself and exports nothing.
#   CALIBRATION  the OPENCV set and all it needs, OpenCV's objdetect and imgproc
#              modules linked, and nlohmann json 3.11 or later on the include path
#              as nlohmann/json.hpp. Like OPENCV, the set compiles into the
#              application itself and exports nothing.
#   WMFVIDEO   the UTILITY, COREAPP and VIDEO include folders
#   V4L2VIDEO  find_package(JPEG REQUIRED) before it links MIKAN_COMMON_V4L2VIDEO_LIBS,
#              plus the COREAPP and VIDEO include folders
#   AVFVIDEO   the COREAPP and VIDEO include folders, the OBJCXX language enabled,
#              and on MIKAN_COMMON_AVFVIDEO_OBJCXX_SOURCES the compile option
#              -fobjc-arc and, in a unity build, SKIP_UNITY_BUILD_INCLUSION.
#              It links MIKAN_COMMON_AVFVIDEO_LIBS. An application that opens a
#              camera carries NSCameraUsageDescription in its Info.plist.
#   ONNX       the COREAPP and UTILITY include folders, the headers of ONNX Runtime
#              1.20 on the include path with its library linked, and
#              MIKAN_COMMON_ONNX_LIBS linked. On Windows the runtime is the DirectML
#              package, which holds dml_provider_factory.h. On Linux the CUDA
#              provider needs the GPU package, and the NVIDIA libraries it loads
#              either beside the runtime library or in the system folders. With the
#              CPU package the provider fails to attach and the caller falls back.
#              Like APP, the set compiles into the application itself and exports
#              nothing.

get_filename_component(MIKAN_COMMON_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# -- Utility ------------------------------------------------------------------
set(MIKAN_COMMON_UTILITY_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/Utility")
set(MIKAN_COMMON_UTILITY_HEADERS
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/CudaDriverUtils.h"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/HashUtils.h"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/MemoryUtils.h"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/OSUtils.h"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/PathUtils.h"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/StringUtils.h"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/UsbDeviceIds.h")
set(MIKAN_COMMON_UTILITY_SOURCES
	${MIKAN_COMMON_UTILITY_HEADERS}
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/CudaDriverUtils.cpp"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/HashUtils.cpp"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/OSUtils.cpp"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/PathUtils.cpp"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/StringUtils.cpp"
	"${MIKAN_COMMON_UTILITY_INCLUDE_DIR}/UsbDeviceIds.cpp")
# HashUtils hashes through the platform's own SHA256: CNG on Windows, CommonCrypto
# on macOS, which is part of the system library, and OpenSSL's libcrypto elsewhere,
# where CudaDriverUtils also opens the NVIDIA driver library through the dynamic loader
if(WIN32)
	set(MIKAN_COMMON_UTILITY_LIBS bcrypt)
elseif(APPLE)
	set(MIKAN_COMMON_UTILITY_LIBS "")
else()
	set(MIKAN_COMMON_UTILITY_LIBS OpenSSL::Crypto ${CMAKE_DL_LIBS})
endif()

# -- CoreApp ------------------------------------------------------------------
set(MIKAN_COMMON_COREAPP_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/CoreApp")
set(MIKAN_COMMON_COREAPP_HEADERS
	"${MIKAN_COMMON_COREAPP_INCLUDE_DIR}/Logger.h"
	"${MIKAN_COMMON_COREAPP_INCLUDE_DIR}/MikanProfiler.h"
	"${MIKAN_COMMON_COREAPP_INCLUDE_DIR}/ThreadUtils.h"
	"${MIKAN_COMMON_COREAPP_INCLUDE_DIR}/WorkerThread.h")
set(MIKAN_COMMON_COREAPP_SOURCES
	${MIKAN_COMMON_COREAPP_HEADERS}
	"${MIKAN_COMMON_COREAPP_INCLUDE_DIR}/Logger.cpp"
	"${MIKAN_COMMON_COREAPP_INCLUDE_DIR}/ThreadUtils.cpp"
	"${MIKAN_COMMON_COREAPP_INCLUDE_DIR}/WorkerThread.cpp")

# -- Math (GLM helpers) --------------------------------------------------------
set(MIKAN_COMMON_MATH_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/Math")
set(MIKAN_COMMON_MATH_HEADERS
	"${MIKAN_COMMON_MATH_INCLUDE_DIR}/MathGLM.h"
	"${MIKAN_COMMON_MATH_INCLUDE_DIR}/MathUtility.h"
	"${MIKAN_COMMON_MATH_INCLUDE_DIR}/Transform.h")
set(MIKAN_COMMON_MATH_SOURCES
	${MIKAN_COMMON_MATH_HEADERS}
	"${MIKAN_COMMON_MATH_INCLUDE_DIR}/MathGLM.cpp"
	"${MIKAN_COMMON_MATH_INCLUDE_DIR}/MathUtility.cpp")

# -- App (the application layer) ---------------------------------------------
set(MIKAN_COMMON_APP_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/App")
set(MIKAN_COMMON_APP_HEADERS
	"${MIKAN_COMMON_APP_INCLUDE_DIR}/AutomationProtocol.h"
	"${MIKAN_COMMON_APP_INCLUDE_DIR}/AutomationSocket.h"
	"${MIKAN_COMMON_APP_INCLUDE_DIR}/FrameTimer.h")
set(MIKAN_COMMON_APP_SOURCES
	${MIKAN_COMMON_APP_HEADERS}
	"${MIKAN_COMMON_APP_INCLUDE_DIR}/AutomationProtocol.cpp"
	"${MIKAN_COMMON_APP_INCLUDE_DIR}/AutomationSocket.cpp"
	"${MIKAN_COMMON_APP_INCLUDE_DIR}/FrameTimer.cpp")
# The socket includes the platform socket headers, which on Windows must come
# before any windows.h a unity file has already pulled in
set(MIKAN_COMMON_APP_NO_UNITY_SOURCES
	"${MIKAN_COMMON_APP_INCLUDE_DIR}/AutomationSocket.cpp")

# -- OpenCV (forward declarations, averages, type converters, camera math) -----
set(MIKAN_COMMON_OPENCV_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/OpenCV")
set(MIKAN_COMMON_OPENCV_HEADERS
	"${MIKAN_COMMON_OPENCV_INCLUDE_DIR}/CameraMath.h"
	"${MIKAN_COMMON_OPENCV_INCLUDE_DIR}/MathOpenCV.h"
	"${MIKAN_COMMON_OPENCV_INCLUDE_DIR}/MathTypeConversion.h"
	"${MIKAN_COMMON_OPENCV_INCLUDE_DIR}/OpenCVFwd.h")
set(MIKAN_COMMON_OPENCV_SOURCES
	${MIKAN_COMMON_OPENCV_HEADERS}
	"${MIKAN_COMMON_OPENCV_INCLUDE_DIR}/CameraMath.cpp"
	"${MIKAN_COMMON_OPENCV_INCLUDE_DIR}/MathOpenCV.cpp"
	"${MIKAN_COMMON_OPENCV_INCLUDE_DIR}/MathTypeConversion.cpp")

# -- Calibration (pattern finders, lens calibrator) ----------------------------
set(MIKAN_COMMON_CALIBRATION_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/Calibration")
set(MIKAN_COMMON_CALIBRATION_HEADERS
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder.h"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder_Aruco.h"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder_Charuco.h"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder_Chessboard.h"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternTypes.h"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/MonoLensDistortionCalibrator.h")
set(MIKAN_COMMON_CALIBRATION_SOURCES
	${MIKAN_COMMON_CALIBRATION_HEADERS}
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder.cpp"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder_Aruco.cpp"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder_Charuco.cpp"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/CalibrationPatternFinder_Chessboard.cpp"
	"${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}/MonoLensDistortionCalibrator.cpp")

# -- Video (device interfaces, headers only) ----------------------------------
set(MIKAN_COMMON_VIDEO_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/Video")
set(MIKAN_COMMON_VIDEO_HEADERS
	"${MIKAN_COMMON_VIDEO_INCLUDE_DIR}/IUsbVideoDevice.h"
	"${MIKAN_COMMON_VIDEO_INCLUDE_DIR}/IUsbVideoDeviceManager.h"
	"${MIKAN_COMMON_VIDEO_INCLUDE_DIR}/IVideoDevice.h")
set(MIKAN_COMMON_VIDEO_SOURCES ${MIKAN_COMMON_VIDEO_HEADERS})

# -- WMFVideo (Windows Media Foundation capture backend) ----------------------
set(MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/WMFVideo")
set(MIKAN_COMMON_WMFVIDEO_HEADERS
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/DeviceHotplugNotifier.h"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/MikanWMFVideoDevice.h"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/MikanWMFVideoDeviceManager.h"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFDeviceInfo.h"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFDeviceList.h"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFUtility.h"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFVideoFrameProcessor.h")
set(MIKAN_COMMON_WMFVIDEO_SOURCES
	${MIKAN_COMMON_WMFVIDEO_HEADERS}
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/DeviceHotplugNotifier.cpp"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/MikanWMFVideoDevice.cpp"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/MikanWMFVideoDeviceManager.cpp"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFDeviceInfo.cpp"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFDeviceList.cpp"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFUtility.cpp"
	"${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}/WMFVideoFrameProcessor.cpp")
set(MIKAN_COMMON_WMFVIDEO_LIBS mfplat mf mfuuid mfreadwrite wmcodecdspuuid winmm shlwapi)

# -- V4L2Video (Linux V4L2 capture backend) -----------------------------------
set(MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/V4L2Video")
set(MIKAN_COMMON_V4L2VIDEO_HEADERS
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/MikanV4L2VideoDevice.h"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/MikanV4L2VideoDeviceManager.h"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2DeviceInfo.h"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2DeviceList.h"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2JpegDecoder.h"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2VideoFrameStream.h")
set(MIKAN_COMMON_V4L2VIDEO_SOURCES
	${MIKAN_COMMON_V4L2VIDEO_HEADERS}
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/MikanV4L2VideoDevice.cpp"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/MikanV4L2VideoDeviceManager.cpp"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2DeviceInfo.cpp"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2DeviceList.cpp"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2JpegDecoder.cpp"
	"${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2VideoFrameStream.cpp")
set(MIKAN_COMMON_V4L2VIDEO_LIBS JPEG::JPEG)

# -- AVFVideo (macOS AVFoundation capture backend) ----------------------------
set(MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/AVFVideo")
set(MIKAN_COMMON_AVFVIDEO_HEADERS
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFDeviceInfo.h"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFDeviceList.h"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFVideoFrameStream.h"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/MikanAVFVideoDevice.h"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/MikanAVFVideoDeviceManager.h"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/UvcCameraControl.h")
# The Objective-C++ sources, which a unity build compiles on their own and
# which need automatic reference counting
set(MIKAN_COMMON_AVFVIDEO_OBJCXX_SOURCES
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFDeviceList.mm"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFVideoFrameStream.mm")
set(MIKAN_COMMON_AVFVIDEO_SOURCES
	${MIKAN_COMMON_AVFVIDEO_HEADERS}
	${MIKAN_COMMON_AVFVIDEO_OBJCXX_SOURCES}
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFDeviceInfo.cpp"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/MikanAVFVideoDevice.cpp"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/MikanAVFVideoDeviceManager.cpp"
	"${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/UvcCameraControl.cpp")
set(MIKAN_COMMON_AVFVIDEO_LIBS
	"-framework AVFoundation"
	"-framework CoreMedia"
	"-framework CoreVideo"
	"-framework IOKit"
	"-framework CoreFoundation"
	"-framework Foundation")

# -- Onnx (the platform's GPU execution provider for ONNX Runtime) ------------
set(MIKAN_COMMON_ONNX_INCLUDE_DIR "${MIKAN_COMMON_ROOT_DIR}/src/Onnx")
set(MIKAN_COMMON_ONNX_HEADERS
	"${MIKAN_COMMON_ONNX_INCLUDE_DIR}/OnnxProviders.h")
set(MIKAN_COMMON_ONNX_SOURCES
	${MIKAN_COMMON_ONNX_HEADERS}
	"${MIKAN_COMMON_ONNX_INCLUDE_DIR}/OnnxProviders.cpp")
# DXGI names the DirectML adapter on Windows. Elsewhere the CUDA provider's
# libraries are opened through the dynamic loader.
if(WIN32)
	set(MIKAN_COMMON_ONNX_LIBS dxgi)
else()
	set(MIKAN_COMMON_ONNX_LIBS ${CMAKE_DL_LIBS})
endif()
