cmake_minimum_required(VERSION 3.22)

project(MikanCommon LANGUAGES CXX)

# MikanCommon is consumed as source sets through cmake/MikanCommonSources.cmake.
# A project that fetches this repo gets nothing from this file. Built on its
# own, it compiles and links every set the two ways its consumers do, so a
# change that breaks either shape fails here first.
if(NOT PROJECT_IS_TOP_LEVEL)
	return()
endif()

if(NOT (WIN32 AND MSVC) AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
	message(FATAL_ERROR "The standalone build covers Windows with MSVC, and Linux")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
	add_compile_options(/MP /W3)
else()
	add_compile_options(-Wall)
	# The V4L2 backend decodes Motion-JPEG modes itself
	find_package(JPEG REQUIRED)
	find_package(Threads REQUIRED)
	# HashUtils hashes through libcrypto
	find_package(OpenSSL REQUIRED)
endif()

include(cmake/MikanCommonSources.cmake)

# The MATH set is written against GLM, and the two consumers pin different
# commits of it. Each is fetched as sources alone: the folder named by
# SOURCE_SUBDIR does not exist, so no GLM target joins this build.
include(FetchContent)
FetchContent_Declare(glm_mikanxr
	GIT_REPOSITORY "https://github.com/g-truc/glm.git"
	GIT_TAG "cc98465e3508535ba8c7f6208df934c156a018dc"
	SOURCE_SUBDIR "headers-only")
FetchContent_Declare(glm_mikantrack
	GIT_REPOSITORY "https://github.com/g-truc/glm.git"
	GIT_TAG "6f14f4792a0cde5d0cf2c910506724d61cb95834"
	SOURCE_SUBDIR "headers-only")
FetchContent_MakeAvailable(glm_mikanxr glm_mikantrack)

# The profiler macros wrap Tracy, and both consumers pin v0.15.0. Its client
# is one source file, compiled into each executable below, so the archive of
# that commit is fetched as sources alone as well.
FetchContent_Declare(tracy
	URL "https://github.com/wolfpld/tracy/archive/f2a4f2529e7e71844c9e434b877770a21ecf7587.tar.gz"
	SOURCE_SUBDIR "headers-only")
FetchContent_MakeAvailable(tracy)

# The lens calibrator writes its capture set through nlohmann json, and the two
# consumers vendor different releases of it. Each is fetched as its one header.
FetchContent_Declare(nlohmann_json_mikanxr
	URL "https://github.com/nlohmann/json/releases/download/v3.11.3/include.zip"
	SOURCE_SUBDIR "headers-only")
FetchContent_Declare(nlohmann_json_mikantrack
	URL "https://github.com/nlohmann/json/releases/download/v3.12.0/include.zip"
	SOURCE_SUBDIR "headers-only")
FetchContent_MakeAvailable(nlohmann_json_mikanxr nlohmann_json_mikantrack)
set(MIKAN_COMMON_TRACY_CLIENT_SRC "${tracy_SOURCE_DIR}/public/TracyClient.cpp")
# The client is not this repo's code: it stays out of the unity file and its
# warnings stay out of the build log
if(MSVC)
	set_source_files_properties(${MIKAN_COMMON_TRACY_CLIENT_SRC} PROPERTIES
		SKIP_UNITY_BUILD_INCLUSION ON COMPILE_OPTIONS "/w")
else()
	set_source_files_properties(${MIKAN_COMMON_TRACY_CLIENT_SRC} PROPERTIES
		SKIP_UNITY_BUILD_INCLUSION ON COMPILE_OPTIONS "-w")
endif()

# The OPENCV set links OpenCV's core and calib3d modules, and the CALIBRATION
# set its objdetect and imgproc modules. Both consumers use 4.10.0, and this
# build takes whichever OpenCV the OpenCV_DIR cache entry names: a consumer's
# prebuilt pack, or a source build of those modules.
find_package(OpenCV REQUIRED)
if(OpenCV_VERSION VERSION_LESS 4.7)
	message(FATAL_ERROR "The OPENCV set needs OpenCV 4.7 or later, found ${OpenCV_VERSION}")
endif()

# The ONNX set compiles against an ONNX Runtime 1.20 package folder in the
# layout both applications' setup scripts leave in deps/onnxruntime: the
# headers under build/native/include and the library under
# runtimes/<platform>/native. On Windows it is the DirectML package. Without a
# folder named the set is left out, since nothing else in this build needs
# ONNX Runtime.
set(MIKAN_COMMON_ONNXRUNTIME_DIR "" CACHE PATH
	"ONNX Runtime package folder the ONNX set compiles against. Empty leaves the set out")
set(MIKAN_COMMON_STANDALONE_ONNX OFF)
if(MIKAN_COMMON_ONNXRUNTIME_DIR)
	file(TO_CMAKE_PATH "${MIKAN_COMMON_ONNXRUNTIME_DIR}" MIKAN_COMMON_ONNXRUNTIME_ROOT)
	set(MIKAN_COMMON_ONNXRUNTIME_INCLUDE_DIR "${MIKAN_COMMON_ONNXRUNTIME_ROOT}/build/native/include")
	set(MIKAN_COMMON_ONNXRUNTIME_REQUIRED_FILES "${MIKAN_COMMON_ONNXRUNTIME_INCLUDE_DIR}/onnxruntime_cxx_api.h")
	if(WIN32)
		set(MIKAN_COMMON_ONNXRUNTIME_LIB_DIR "${MIKAN_COMMON_ONNXRUNTIME_ROOT}/runtimes/win-x64/native")
		set(MIKAN_COMMON_ONNXRUNTIME_LIBRARY "${MIKAN_COMMON_ONNXRUNTIME_LIB_DIR}/onnxruntime.lib")
		set(MIKAN_COMMON_ONNXRUNTIME_RUNTIME "${MIKAN_COMMON_ONNXRUNTIME_LIB_DIR}/onnxruntime.dll")
		list(APPEND MIKAN_COMMON_ONNXRUNTIME_REQUIRED_FILES "${MIKAN_COMMON_ONNXRUNTIME_INCLUDE_DIR}/dml_provider_factory.h")
	else()
		set(MIKAN_COMMON_ONNXRUNTIME_LIB_DIR "${MIKAN_COMMON_ONNXRUNTIME_ROOT}/runtimes/linux-x64/native")
		set(MIKAN_COMMON_ONNXRUNTIME_LIBRARY "${MIKAN_COMMON_ONNXRUNTIME_LIB_DIR}/libonnxruntime.so")
		# The library's soname, which is the name the checks ask the loader for.
		# The package ships the bare name alone, and a setup script adds the link.
		set(MIKAN_COMMON_ONNXRUNTIME_RUNTIME "${MIKAN_COMMON_ONNXRUNTIME_LIB_DIR}/libonnxruntime.so.1")
	endif()
	list(APPEND MIKAN_COMMON_ONNXRUNTIME_REQUIRED_FILES
		"${MIKAN_COMMON_ONNXRUNTIME_LIBRARY}" "${MIKAN_COMMON_ONNXRUNTIME_RUNTIME}")
	foreach(onnxruntime_file ${MIKAN_COMMON_ONNXRUNTIME_REQUIRED_FILES})
		if(NOT EXISTS "${onnxruntime_file}")
			message(FATAL_ERROR "MIKAN_COMMON_ONNXRUNTIME_DIR names no ONNX Runtime package this build can use: ${onnxruntime_file} is missing")
		endif()
	endforeach()
	set(MIKAN_COMMON_STANDALONE_ONNX ON)
	message(STATUS "ONNX set: compiled against the ONNX Runtime in ${MIKAN_COMMON_ONNXRUNTIME_ROOT}")
else()
	message(STATUS "ONNX set: left out, since MIKAN_COMMON_ONNXRUNTIME_DIR names no ONNX Runtime package")
endif()

set(MIKAN_COMMON_STANDALONE_DIR "${CMAKE_CURRENT_LIST_DIR}/standalone")
file(GLOB MIKAN_COMMON_STANDALONE_SRC
	"${MIKAN_COMMON_STANDALONE_DIR}/*.h"
	"${MIKAN_COMMON_STANDALONE_DIR}/*.cpp")

# The socket sources include the platform socket headers themselves, so they
# stay out of the unity file
set_source_files_properties(
	${MIKAN_COMMON_APP_NO_UNITY_SOURCES}
	"${MIKAN_COMMON_STANDALONE_DIR}/LoopbackClient.cpp"
	PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

# Every set this platform uses compiled straight into one executable, so each
# symbol a set references has to resolve at link time
function(mikan_common_add_standalone target)
	add_executable(${target}
		${MIKAN_COMMON_STANDALONE_SRC}
		${MIKAN_COMMON_UTILITY_SOURCES}
		${MIKAN_COMMON_COREAPP_SOURCES}
		${MIKAN_COMMON_MATH_SOURCES}
		${MIKAN_COMMON_APP_SOURCES}
		${MIKAN_COMMON_OPENCV_SOURCES}
		${MIKAN_COMMON_CALIBRATION_SOURCES}
		${MIKAN_COMMON_VIDEO_SOURCES}
		${MIKAN_COMMON_TRACY_CLIENT_SRC})
	target_include_directories(${target} PRIVATE
		${MIKAN_COMMON_STANDALONE_DIR}
		${MIKAN_COMMON_UTILITY_INCLUDE_DIR}
		${MIKAN_COMMON_COREAPP_INCLUDE_DIR}
		${MIKAN_COMMON_MATH_INCLUDE_DIR}
		${MIKAN_COMMON_APP_INCLUDE_DIR}
		${MIKAN_COMMON_OPENCV_INCLUDE_DIR}
		${MIKAN_COMMON_CALIBRATION_INCLUDE_DIR}
		${MIKAN_COMMON_VIDEO_INCLUDE_DIR})
	target_include_directories(${target} SYSTEM PRIVATE "${tracy_SOURCE_DIR}/public" ${OpenCV_INCLUDE_DIRS})
	target_link_libraries(${target} PRIVATE ${OpenCV_LIBS} ${MIKAN_COMMON_UTILITY_LIBS})
	target_compile_definitions(${target} PRIVATE
		MIKAN_PROJECTS_FOLDER_NAME="MikanCommon"
		MIKAN_FONT_FOLDER_NAME="font"
		# The profiler client as both consumers build it: it records only while a
		# viewer is connected, and listens on this machine alone
		MIKAN_TRACY
		TRACY_ENABLE
		TRACY_ON_DEMAND
		TRACY_ONLY_LOCALHOST
		TRACY_NO_BROADCAST)

	if(WIN32)
		target_sources(${target} PRIVATE ${MIKAN_COMMON_WMFVIDEO_SOURCES})
		target_include_directories(${target} PRIVATE ${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR})
		target_compile_definitions(${target} PRIVATE
			NOMINMAX
			_CRT_SECURE_NO_WARNINGS
			_SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
		target_link_libraries(${target} PRIVATE ${MIKAN_COMMON_WMFVIDEO_LIBS} delayimp)
		# Media Foundation loads on first use, so the checks that need no camera
		# run on a machine that does not have it installed
		target_link_options(${target} PRIVATE
			/DELAYLOAD:mfplat.dll /DELAYLOAD:mf.dll /DELAYLOAD:mfreadwrite.dll)
	else()
		target_sources(${target} PRIVATE ${MIKAN_COMMON_V4L2VIDEO_SOURCES})
		target_include_directories(${target} PRIVATE ${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR})
		target_link_libraries(${target} PRIVATE ${MIKAN_COMMON_V4L2VIDEO_LIBS} Threads::Threads ${CMAKE_DL_LIBS})
	endif()

	if(MIKAN_COMMON_STANDALONE_ONNX)
		target_sources(${target} PRIVATE ${MIKAN_COMMON_ONNX_SOURCES})
		target_include_directories(${target} PRIVATE ${MIKAN_COMMON_ONNX_INCLUDE_DIR})
		target_include_directories(${target} SYSTEM PRIVATE ${MIKAN_COMMON_ONNXRUNTIME_INCLUDE_DIR})
		target_link_libraries(${target} PRIVATE ${MIKAN_COMMON_ONNXRUNTIME_LIBRARY} ${MIKAN_COMMON_ONNX_LIBS})
		target_compile_definitions(${target} PRIVATE MIKAN_COMMON_STANDALONE_ONNX)
		# Windows carries an onnxruntime.dll of its own in the system folder, which the
		# loader finds before any folder on the path, so the package's copy goes beside
		# the executable. On Linux the folder of a library linked by path is on the
		# build run path.
		if(WIN32)
			add_custom_command(TARGET ${target} POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MIKAN_COMMON_ONNXRUNTIME_RUNTIME}" $<TARGET_FILE_DIR:${target}>
				VERBATIM)
		endif()
	endif()
endfunction()

# The shape MikanXR compiles: unity build, its GLM commit and nlohmann json release, a profiler the
# program starts and stops itself, and on Windows the full windows.h
mikan_common_add_standalone(MikanCommonStandaloneUnity)
set_target_properties(MikanCommonStandaloneUnity PROPERTIES UNITY_BUILD ON)
target_include_directories(MikanCommonStandaloneUnity SYSTEM PRIVATE
	${glm_mikanxr_SOURCE_DIR} ${nlohmann_json_mikanxr_SOURCE_DIR}/single_include)
target_compile_definitions(MikanCommonStandaloneUnity PRIVATE
	TRACY_MANUAL_LIFETIME TRACY_DELAYED_INIT TRACY_NO_CRASH_HANDLER TRACY_DATA_PORT=8288)

# The shape MikanTrack compiles: one translation unit per file, its nlohmann json
# release, its GLM commit with the experimental extensions switched on, a profiler that runs for the
# life of the process, and on Windows the lean windows.h
mikan_common_add_standalone(MikanCommonStandaloneLean)
target_include_directories(MikanCommonStandaloneLean SYSTEM PRIVATE
	${glm_mikantrack_SOURCE_DIR} ${nlohmann_json_mikantrack_SOURCE_DIR}/single_include)
target_compile_definitions(MikanCommonStandaloneLean PRIVATE GLM_ENABLE_EXPERIMENTAL TRACY_DATA_PORT=8289)
if(WIN32)
	target_compile_definitions(MikanCommonStandaloneLean PRIVATE WIN32_LEAN_AND_MEAN)
endif()

enable_testing()
add_test(NAME StandaloneUnity COMMAND MikanCommonStandaloneUnity)
add_test(NAME StandaloneLean COMMAND MikanCommonStandaloneLean)
# A prebuilt OpenCV pack on Windows is a DLL beside its import library, which
# the checks have to find when they run
if(WIN32 AND OpenCV_SHARED)
	foreach(opencv_lib ${OpenCV_LIBS})
		if(TARGET ${opencv_lib})
			get_target_property(opencv_dll ${opencv_lib} IMPORTED_LOCATION_RELEASE)
			if(opencv_dll)
				get_filename_component(opencv_dll_dir "${opencv_dll}" DIRECTORY)
				set_property(TEST StandaloneUnity StandaloneLean APPEND PROPERTY
					ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${opencv_dll_dir}")
			endif()
		endif()
	endforeach()
endif()

# The same script the CI format job runs
add_custom_target(FormatCheck
	COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_LIST_DIR}/cmake/RunClangFormat.cmake" -- --check
	VERBATIM)
add_custom_target(Format
	COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_LIST_DIR}/cmake/RunClangFormat.cmake" -- --fix
	VERBATIM)
