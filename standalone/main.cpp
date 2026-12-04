// The standalone build's entry point. Compiling and linking every set is the
// main thing this executable proves. The checks below cover behavior that
// needs no hardware, and --devices adds a pass over the cameras the
// platform's capture backend enumerates on this machine.

#include "AutomationProtocol.h"
#include "AutomationSocket.h"
#include "CalibrationPatternFinder_Aruco.h"
#include "CalibrationPatternFinder_Charuco.h"
#include "CalibrationPatternFinder_Chessboard.h"
#include "CameraMath.h"
#include "CudaDriverUtils.h"
#include "FrameTimer.h"
#include "HashUtils.h"
#include "IUsbVideoDevice.h"
#include "Logger.h"
#include "LoopbackClient.h"
#include "MathGLM.h"
#include "MathOpenCV.h"
#include "MathTypeConversion.h"
#include "MathUtility.h"
#include "MikanProfiler.h"
#include "MonoLensDistortionCalibrator.h"
#include "OSUtils.h"
#include "PathUtils.h"
#include "StringUtils.h"
#include "ThreadUtils.h"
#include "Transform.h"
#include "UsbDeviceIds.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ctime>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "nlohmann/json.hpp"

#if defined(MIKAN_COMMON_STANDALONE_ONNX)
#include "OnnxProviders.h"
#endif

#if defined(_WIN32)
#include "MikanWMFVideoDeviceManager.h"

#include <windows.h>

#include <mfapi.h>

using PlatformVideoDeviceManager= MikanWMFVideoDeviceManager;
#else
#include "MikanV4L2VideoDeviceManager.h"

#include <pthread.h>

using PlatformVideoDeviceManager= MikanV4L2VideoDeviceManager;
#endif

namespace
{
int g_failureCount= 0;

void check(bool bCondition, const char* description)
{
	if (!bCondition)
	{
		printf("FAILED: %s\n", description);
		++g_failureCount;
	}
}

void checkUsbDeviceIds()
{
	unsigned int vendorId= 0;
	unsigned int productId= 0;

	check(parseUsbDeviceIds("\\\\?\\usb#vid_046d&pid_082d&mi_00#7&1a2b3c4d&0&0000#{guid}\\global", vendorId, productId)
			  && vendorId == 0x046d && productId == 0x082d,
		  "a lower case USB symbolic link yields its ids");
	check(parseUsbDeviceIds("\\\\?\\USB#VID_0C45&PID_6366#sn#{guid}", vendorId, productId) && vendorId == 0x0c45
			  && productId == 0x6366,
		  "an upper case USB symbolic link yields its ids");
	check(!parseUsbDeviceIds("\\\\?\\root#media#0000#{guid}\\global", vendorId, productId),
		  "a streamed camera symbolic link has no USB ids");
	check(!parseUsbDeviceIds("/dev/v4l/by-id/usb-no_such_camera-video-index0", vendorId, productId),
		  "a video node that does not exist has no USB ids");
}

void checkHashUtils()
{
	const char* abcDigest= "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
	const unsigned char abc[]= {'a', 'b', 'c'};
	check(HashUtils::sha256Bytes(abc, sizeof(abc)) == abcDigest, "a buffer hashes to its published SHA256");
	check(HashUtils::sha256Bytes(nullptr, 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
		  "an empty buffer hashes to the SHA256 of nothing");

	const std::filesystem::path hashedFilePath=
		std::filesystem::temp_directory_path() / "MikanCommonStandaloneHashCheck.bin";
	{
		std::ofstream hashedFile(hashedFilePath, std::ios::binary | std::ios::trunc);
		hashedFile.write((const char*)abc, sizeof(abc));
	}
	check(HashUtils::sha256File(hashedFilePath) == abcDigest, "a file hashes to the SHA256 of its bytes");
	const char* upperAbcDigest= "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD";
	check(HashUtils::verifyFileSha256(hashedFilePath, upperAbcDigest) && HashUtils::verifyFileSha256(hashedFilePath, "")
			  && !HashUtils::verifyFileSha256(hashedFilePath, std::string(64, '0')),
		  "a file verifies against its hash in either case, against no hash, and not against another");

	const std::atomic<bool> bCancelled(true);
	check(HashUtils::sha256File(hashedFilePath, &bCancelled).empty(), "a cancelled file hash yields no digest");

	std::error_code errorCode;
	std::filesystem::remove(hashedFilePath, errorCode);
	check(HashUtils::sha256File(hashedFilePath).empty(), "a file that cannot be opened yields no digest");
}

void checkThreadUtils()
{
	// Over a second, so the sleep holds a whole second as well as a fraction of one
	const std::chrono::steady_clock::time_point sleepStart= std::chrono::steady_clock::now();
	ThreadUtils::sleepMilliseconds(1005);
	check(std::chrono::steady_clock::now() - sleepStart >= std::chrono::milliseconds(1000),
		  "a sleep of over a second lasts that long");

#if defined(__linux__)
	// The kernel holds 15 characters of a thread's name
	char kernelName[16]= {};
	std::thread namedThread(
		[&kernelName]()
		{
			ThreadUtils::setCurrentThreadName("StandaloneNamedThread");
			pthread_getname_np(pthread_self(), kernelName, sizeof(kernelName));
		});
	namedThread.join();
	check(strcmp(kernelName, "StandaloneNamed") == 0, "a thread takes its name, cut to what the kernel holds");
#endif
}

void checkPathUtils()
{
	check(PathUtils::getProjectsRootDirectory().filename() == MIKAN_PROJECTS_FOLDER_NAME,
		  "the projects root ends in the application's folder name");
	check(PathUtils::getFontPath("body").parent_path().filename() == MIKAN_FONT_FOLDER_NAME,
		  "a font path sits in the application's font folder");
	check(!PathUtils::getLocalDataDirectory().empty(), "the local data directory resolves");
}

void checkStringUtils()
{
	wchar_t wideBuffer[8];
	check(StringUtils::formatWString(wideBuffer, 0, L"%d", 7) == 0, "formatting into an empty buffer writes nothing");
	check(StringUtils::formatWString(wideBuffer, std::size(wideBuffer), L"%d", 7) == 1 && wideBuffer[0] == L'7',
		  "formatting a wide string counts characters");

	char narrowBuffer[4]= {'x', 'x', 'x', 'x'};
	StringUtils::copyString(narrowBuffer, sizeof(narrowBuffer), "abcdef");
	check(strcmp(narrowBuffer, "abc") == 0, "a copied string is truncated to fit with its terminator");
	StringUtils::copyString(narrowBuffer, sizeof(narrowBuffer), nullptr);
	check(narrowBuffer[0] == 0, "copying a null string writes an empty one");

	check(StringUtils::compareIgnoreCase("MJPG", "mjpg") == 0, "strings differing only in case compare equal");
	check(StringUtils::compareIgnoreCase("abc", "abd") < 0, "an ignore case compare still orders strings");
}

// A machine without an NVIDIA driver reports 0, so any answer that is not
// negative passes. What the check proves is that asking does not fault.
void checkCudaDriverUtils()
{
	const int driverVersion= CudaDriverUtils::getInstalledCudaDriverVersion();
	printf("CUDA version the NVIDIA driver supports: %d\n", driverVersion);
	check(driverVersion >= 0, "asking for the NVIDIA driver's CUDA version returns a version or 0");
}

#if defined(MIKAN_COMMON_STANDALONE_ONNX)
// The provider is the platform's, and asking whether it attaches returns rather than
// faulting. Either answer passes: a machine without the GPU, its driver or the
// provider's libraries says no and logs why.
void checkOnnxProviders()
{
#if defined(_WIN32)
	const char* expectedProviderName= "DirectML";
#elif defined(__linux__)
	const char* expectedProviderName= "CUDA";
#else
	const char* expectedProviderName= "none";
#endif
	check(strcmp(OnnxProviders::getGpuProviderName(), expectedProviderName) == 0,
		  "the GPU execution provider is the platform's");

	const bool bAvailable= OnnxProviders::isGpuProviderAvailable();
	printf("%s execution provider: %s\n", OnnxProviders::getGpuProviderName(),
		   bAvailable ? "available" : "unavailable");
}
#endif

void checkOSUtils()
{
	// One year of days after the epoch is the first midnight of 1971
	std::tm utcTime= {};
	check(OSUtils::toUtcTime((std::time_t)(365 * 86400), utcTime) && utcTime.tm_year == 71 && utcTime.tm_mon == 0
			  && utcTime.tm_mday == 1 && utcTime.tm_hour == 0,
		  "a timestamp breaks down into UTC calendar time");

	std::tm localTime= {};
	check(OSUtils::toLocalTime((std::time_t)(365 * 86400), localTime), "a timestamp breaks down into local time");

	check(!OSUtils::openUrl("file:///etc/hosts"), "a URL that is not http or https is refused");
}

void checkMath()
{
	const float epsilon= 1e-4f;

	check(clampf(5.f, 0.f, 1.f) == 1.f && clampf(-5.f, 0.f, 1.f) == 0.f, "a clamp holds a value inside its range");
	check(lerpf(2.f, 4.f, 0.5f) == 3.f, "a lerp at one half is the midpoint");
	check(is_nearly_equal(degrees_to_radians(180.f), k_real_pi, epsilon)
			  && is_nearly_equal(radians_to_degrees(k_real_pi), 180.f, epsilon),
		  "half a turn converts between degrees and radians");

	// GLM leaves a default constructed quaternion and matrix unset, so the transform sets both
	const GlmTransform defaultTransform;
	const glm::quat& defaultRotation= defaultTransform.getRotation();
	check(defaultRotation.w == 1.f && defaultRotation.x == 0.f && defaultRotation.y == 0.f && defaultRotation.z == 0.f,
		  "a default transform has an identity rotation");
	check(defaultTransform.getMat4() == glm::mat4(1.f), "a default transform has an identity matrix");

	const glm::vec3 from(1.f, 0.f, 0.f);
	const glm::vec3 to(0.f, 3.f, 0.f);
	check(glm_vec3_is_nearly_equal(glm_shortest_arc(from, to) * from, glm::vec3(0.f, 1.f, 0.f), epsilon),
		  "the shortest arc carries one direction onto another, whatever their lengths");
	check(glm_shortest_arc(from, 2.f * from).w == 1.f, "the shortest arc between parallel directions is the identity");
	check(glm_shortest_arc(glm::vec3(0.f), to).w == 1.f, "the shortest arc from a zero vector is the identity");
	check(glm_vec3_is_nearly_equal(glm_shortest_arc(from, -from) * from, -from, epsilon),
		  "the shortest arc between opposite directions is a half turn");
}

// Every profiler macro, against a real profiler client. Nothing is recorded,
// since no viewer is connected: what this proves is that each macro compiles
// and runs in the lifetime mode this executable's client was built for.
void checkProfiler()
{
	MIKAN_PROFILE_STARTUP();

	// The zones close with this scope, before the profiler stops
	{
		MIKAN_PROFILE_THREAD("Standalone checks");
		MIKAN_PROFILE_FUNCTION();
		MIKAN_PROFILE_SCOPE("Profiler check");

		const char zoneText[]= "zone text";
		MIKAN_PROFILE_SCOPE_TEXT("Profiler text check", zoneText, sizeof(zoneText) - 1);

		MIKAN_PROFILE_PLOT("Profiler check value", 1.0);
		MIKAN_PROFILE_FRAME();
		MIKAN_PROFILE_FRAME_NAMED("Profiler check frame");

		check(!MIKAN_PROFILE_IS_CONNECTED(), "no profiler viewer is connected to a check run");
	}

	MIKAN_PROFILE_SHUTDOWN();
}

// The frame timer against the steady clock. A sleep is never shorter than asked
// for, so the first two checks are floors. The timer sleeps for the whole
// milliseconds left before a frame's deadline, so a frame can end up to a
// millisecond early, and each floor allows that. The last check is a ceiling,
// with half an interval of slack for a busy machine.
void checkFrameTimer()
{
	using Clock= std::chrono::steady_clock;
	using std::chrono::milliseconds;

	{
		const Clock::time_point start= Clock::now();
		FrameTimer frameTimer(5);

		frameTimer.waitForNextFrame();
		check(Clock::now() - start >= milliseconds(4), "the first frame ends within a millisecond of one interval in");

		frameTimer.waitForNextFrame();
		check(Clock::now() - start >= milliseconds(9),
			  "the second frame ends within a millisecond of two intervals in");
	}

	{
		FrameTimer frameTimer(200);
		std::this_thread::sleep_for(milliseconds(220));

		const Clock::time_point waitStart= Clock::now();
		frameTimer.waitForNextFrame();
		check(Clock::now() - waitStart < milliseconds(100),
			  "a frame that ran past its interval is not held any longer");
	}
}

bool tokenizesTo(const std::string& line, const std::vector<std::string>& expected)
{
	std::vector<std::string> tokens;
	std::string error;
	return AutomationProtocol::tokenizeCommandLine(line, tokens, error) && tokens == expected;
}

void checkAutomationProtocol()
{
	using AutomationProtocol::frameReply;
	using AutomationProtocol::remainderAfterTokens;

	check(tokenizesTo("app info", {"app", "info"}) && tokenizesTo("  property   get\tx ", {"property", "get", "x"})
			  && tokenizesTo("", {}),
		  "a command line splits on runs of spaces and tabs");
	check(tokenizesTo("app open \"C:\\Projects\\My Project.mikan\"", {"app", "open", "C:\\Projects\\My Project.mikan"})
			  && tokenizesTo("set name \"\"", {"set", "name", ""}) && tokenizesTo("a\"b c\"d", {"ab cd"}),
		  "a quoted span keeps its spaces and may be empty");
	check(tokenizesTo("say \"a \\\"quoted\\\" word\"", {"say", "a \"quoted\" word"})
			  && tokenizesTo("path \"a\\\\b\"", {"path", "a\\b"}),
		  "an escape inside quotes gives a literal quote or backslash");

	std::vector<std::string> tokens;
	std::string error;
	check(!AutomationProtocol::tokenizeCommandLine("app open \"C:\\unterminated", tokens, error) && !error.empty()
			  && tokens.empty(),
		  "an unterminated quote is a parse error with no tokens");

	check(frameReply({}) == "0\r\n" && frameReply({"value"}) == "1\r\nvalue\r\n"
			  && frameReply({"a", "b", "c"}) == "3\r\na\r\nb\r\nc\r\n",
		  "a reply is its line count and then that many lines");
	check(frameReply({"line1\nline2"}) == "2\r\nline1\r\nline2\r\n"
			  && frameReply({"a\r\nb", "c"}) == "3\r\na\r\nb\r\nc\r\n"
			  && frameReply({"trailing\n"}) == "2\r\ntrailing\r\n\r\n",
		  "a reply entry holding newlines is counted as the lines it becomes");

	check(remainderAfterTokens("script eval Sys 12 print(\"a b\")", 4) == "print(\"a b\")"
			  && remainderAfterTokens("a  b   c d", 2) == "c d"
			  && remainderAfterTokens("\"one token\" tail", 1) == "tail" && remainderAfterTokens("a b", 2) == ""
			  && remainderAfterTokens("a b", 5) == "",
		  "the text after a number of tokens comes back untokenized");
}

// Polls the server, which has no thread of its own, until the condition holds.
// The two seconds are a ceiling for a busy machine: a pass returns at once.
bool pollUntil(AutomationSocket& serverSocket, const std::function<bool()>& condition)
{
	const std::chrono::steady_clock::time_point deadline= std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (std::chrono::steady_clock::now() < deadline)
	{
		serverSocket.poll();
		if (condition())
			return true;

		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	return false;
}

// The socket against a real client over the loopback interface, on a port the
// OS picks so the check cannot collide with a running application
void checkAutomationSocket()
{
	AutomationSocket serverSocket(0);
	check(serverSocket.isListening() && serverSocket.getBoundPort() != 0,
		  "a socket asked for port 0 listens on a port the OS picked");
	if (!serverSocket.isListening())
		return;

	const uint16_t port= serverSocket.getBoundPort();
	std::vector<std::string> receivedLines;
	int connectCount= 0;
	int disconnectCount= 0;
	serverSocket.onLineReceived= [&receivedLines](const std::string& line) { receivedLines.push_back(line); };
	serverSocket.onClientConnected= [&connectCount]() { ++connectCount; };
	serverSocket.onClientDisconnected= [&disconnectCount]() { ++disconnectCount; };

	{
		LoopbackClient client(port);
		check(client.isConnected(), "a client connects to the listening port");
		check(pollUntil(serverSocket, [&serverSocket]() { return serverSocket.isClientConnected(); })
				  && connectCount == 1 && serverSocket.getClientAddress() == "127.0.0.1",
			  "the socket accepts the client and reports its address");

		check(client.sendText("app info\r\nsecond")
				  && pollUntil(serverSocket, [&receivedLines]() { return receivedLines.size() == 1; })
				  && receivedLines[0] == "app info",
			  "a line arrives without its terminator, and a partial line waits for its end");
		check(client.sendText(" line\n")
				  && pollUntil(serverSocket, [&receivedLines]() { return receivedLines.size() == 2; })
				  && receivedLines[1] == "second line",
			  "a line sent in two pieces arrives as one");

		const std::string reply= AutomationProtocol::frameReply({"stage MainMenu"});
		std::string clientText;
		check(serverSocket.sendText(reply)
				  && pollUntil(serverSocket, [&client, &clientText, &reply]()
							   { return !client.receiveAvailable(clientText) || clientText.size() >= reply.size(); })
				  && clientText == reply,
			  "a framed reply reaches the client");

		client.close();
		check(pollUntil(serverSocket, [&serverSocket]() { return !serverSocket.isClientConnected(); })
				  && disconnectCount == 1 && serverSocket.getClientAddress().empty(),
			  "the socket notices the client closing");
	}

	{
		LoopbackClient client(port);
		check(client.isConnected()
				  && pollUntil(serverSocket, [&serverSocket]() { return serverSocket.isClientConnected(); })
				  && connectCount == 2,
			  "the socket accepts a second client after the first");

		serverSocket.disconnectClient("check");
		std::string clientText;
		check(!serverSocket.isClientConnected() && disconnectCount == 2
				  && pollUntil(serverSocket, [&client, &clientText]() { return !client.receiveAvailable(clientText); }),
			  "a client the socket drops sees its connection close");
	}

	serverSocket.close();
	check(!serverSocket.isListening() && serverSocket.getBoundPort() == 0, "a closed socket holds no port");
}

void listDevicesOfManager()
{
	PlatformVideoDeviceManager deviceManager;
	check(deviceManager.startup(), "the device manager starts");
	deviceManager.update(0.f);

	const size_t deviceCount= deviceManager.getDeviceCount();
	printf("%zu video device(s)\n", deviceCount);
	for (size_t deviceIndex= 0; deviceIndex < deviceCount; ++deviceIndex)
	{
		IUsbVideoDevice* device= deviceManager.getDeviceByIndex(deviceIndex);
		check(device != nullptr, "an enumerated device is reachable by index");
		if (device != nullptr)
		{
			printf("  %zu: %s\n", deviceIndex, device->getFriendlyName());

			unsigned int vendorId= 0;
			unsigned int productId= 0;
			if (parseUsbDeviceIds(device->getDevicePath(), vendorId, productId))
				printf("     USB ids %04x:%04x\n", vendorId, productId);
			else
				printf("     no USB ids\n");
		}
	}

	deviceManager.shutdown();
}

void listDevices()
{
#if defined(_WIN32)
	const HRESULT hr= MFStartup(MF_VERSION);
	check(SUCCEEDED(hr), "Media Foundation starts");
	if (FAILED(hr))
		return;

	listDevicesOfManager();

	MFShutdown();
#else
	listDevicesOfManager();
#endif
}

// True when two quaternions are the same orientation: a quaternion and its
// negation are, so the comparison is on the size of their dot product
bool isSameOrientation(double dot) { return fabs(fabs(dot) - 1.0) <= 1e-5; }

// The converters between GLM, OpenCV and the application's Mikan types, and
// the averages. GLM and the Mikan matrices store columns and OpenCV stores
// rows, so each matrix check compares one element by row and column on top of
// the round trip, which a converter that kept the storage order would pass.
void checkOpenCVGlue()
{
	// GLM and OpenCV
	glm::dmat4 glmMat4;
	for (int col= 0; col < 4; ++col)
	{
		for (int row= 0; row < 4; ++row)
			glmMat4[col][row]= 10.0 * col + row;
	}
	const glm::dmat3 glmDMat3(glmMat4);
	const glm::mat3 glmMat3(glmDMat3);
	const glm::dmat4x3 glmMat4x3(glmMat4);

	const cv::Matx33f cvMat33f= glm_mat3_to_cv_mat33f(glmMat3);
	check(cvMat33f(0, 1) == glmMat3[1][0] && cv_mat33f_to_glm_mat3(cvMat33f) == glmMat3,
		  "a float 3x3 matrix converts from GLM to OpenCV by row and column, and back");
	const cv::Matx33d cvMat33d= glm_dmat3_to_cv_mat33d(glmDMat3);
	check(cvMat33d(0, 1) == glmDMat3[1][0] && cv_mat33d_to_glm_dmat3(cvMat33d) == glmDMat3,
		  "a double 3x3 matrix converts from GLM to OpenCV by row and column, and back");
	check(glm_dmat3_to_cv_mat33f(glmDMat3)(2, 1) == (float)glmDMat3[1][2],
		  "a double 3x3 GLM matrix converts to a float OpenCV matrix by row and column");
	const cv::Matx34d cvMat34d= glm_dmat4x3_to_cv_mat34d(glmMat4x3);
	check(cvMat34d(1, 3) == glmMat4x3[3][1] && cv_mat34d_to_glm_dmat4x3(cvMat34d) == glmMat4x3,
		  "a 3x4 matrix converts from GLM to OpenCV by row and column, and back");
	const cv::Matx44d cvMat44d= glm_dmat4x4_to_cv_mat44d(glmMat4);
	check(cvMat44d(1, 3) == glmMat4[3][1] && cv_mat44d_to_glm_dmat4(cvMat44d) == glmMat4,
		  "a 4x4 matrix converts from GLM to OpenCV by row and column, and back");

	const glm::dvec3 glmDVec3(1.0, 2.0, 3.0);
	const cv::Vec3d cvVec3d= glm_dvec3_to_cv_vec3d(glmDVec3);
	check(cvVec3d(2) == 3.0 && cv_vec3d_to_glm_dvec3(cvVec3d) == glmDVec3,
		  "a vector converts from GLM to OpenCV and back");
	check(cv_vec3f_to_glm_vec3(cv::Vec3f(1.f, 2.f, 3.f)) == glm::vec3(1.f, 2.f, 3.f),
		  "a float vector converts from OpenCV to GLM");

	const glm::dquat glmDQuat(0.5, -0.5, 0.5, 0.5);
	const cv::Quatd cvQuatd= glm_dquat_to_cv_quatd(glmDQuat);
	check(cvQuatd.w == 0.5 && cvQuatd.x == -0.5 && cv_quatd_to_glm_dquat(cvQuatd) == glmDQuat,
		  "a quaternion converts from GLM to OpenCV and back with w kept first");

	// OpenCV and the Mikan types
	MikanMatrix3d mikanMat3;
	mikanMat3.x0= 0.0;
	mikanMat3.x1= 1.0;
	mikanMat3.x2= 2.0;
	mikanMat3.y0= 10.0;
	mikanMat3.y1= 11.0;
	mikanMat3.y2= 12.0;
	mikanMat3.z0= 20.0;
	mikanMat3.z1= 21.0;
	mikanMat3.z2= 22.0;
	const cv::Matx33d cvFromMikan33d= MikanMatrix3d_to_cv_mat33d(mikanMat3);
	const MikanMatrix3d mikanMat3Back= cv_mat33d_to_MikanMatrix3d(cvFromMikan33d);
	check(cvFromMikan33d(1, 0) == mikanMat3.x1 && cvFromMikan33d(0, 1) == mikanMat3.y0
			  && cvFromMikan33d(2, 1) == mikanMat3.y2 && cvFromMikan33d(1, 2) == mikanMat3.z1,
		  "a Mikan 3x3 matrix converts to OpenCV with x, y and z as its columns");
	check(memcmp(&mikanMat3Back, &mikanMat3, sizeof(MikanMatrix3d)) == 0,
		  "a Mikan 3x3 matrix survives a round trip through OpenCV");
	check(MikanMatrix3d_to_cv_mat33f(mikanMat3)(0, 2) == (float)mikanMat3.z0,
		  "a Mikan 3x3 matrix converts to a float OpenCV matrix by row and column");

	// The converters read the twelve doubles of a 4x3 matrix as four columns of
	// three, in the order the fields are declared
	MikanMatrix4x3d mikanMat4x3;
	double* mikanMat4x3Values= &mikanMat4x3.x0;
	for (int index= 0; index < 12; ++index)
		mikanMat4x3Values[index]= (double)index;
	const cv::Matx34d cvFromMikan34d= MikanMatrix4x3d_to_cv_mat34d(mikanMat4x3);
	bool bColumnsOfThree= true;
	for (int col= 0; col < 4; ++col)
	{
		for (int row= 0; row < 3; ++row)
			bColumnsOfThree= bColumnsOfThree && cvFromMikan34d(row, col) == (double)(col * 3 + row);
	}
	const MikanMatrix4x3d mikanMat4x3Back= MikanMatrix4x3d_to_cv_mat34d(cvFromMikan34d);
	check(bColumnsOfThree, "a Mikan 4x3 matrix converts to OpenCV as four columns of three");
	check(memcmp(&mikanMat4x3Back, &mikanMat4x3, sizeof(MikanMatrix4x3d)) == 0,
		  "a Mikan 4x3 matrix survives a round trip through OpenCV");

	const MikanVector3d mikanVec3d= cv_vec3d_to_MikanVector3d(cvVec3d);
	check(mikanVec3d.x == 1.0 && mikanVec3d.y == 2.0 && mikanVec3d.z == 3.0, "a vector converts from OpenCV to Mikan");
	const MikanQuatd mikanQuatd= cv_quatd_to_MikanQuatd(cvQuatd);
	check(mikanQuatd.w == 0.5 && mikanQuatd.x == -0.5 && mikanQuatd.y == 0.5 && mikanQuatd.z == 0.5,
		  "a quaternion converts from OpenCV to Mikan with w kept first");

	// OpenCV's distortion vector holds the two tangential terms after the
	// first two radial ones
	MikanDistortionCoefficients distortion;
	distortion.k1= 1.0;
	distortion.k2= 2.0;
	distortion.k3= 3.0;
	distortion.k4= 4.0;
	distortion.k5= 5.0;
	distortion.k6= 6.0;
	distortion.p1= 7.0;
	distortion.p2= 8.0;
	const cv::Matx81d cvDistortion= Mikan_distortion_to_cv_vec8(distortion);
	const MikanDistortionCoefficients distortionBack= cv_vec8_to_Mikan_distortion(cvDistortion);
	check(cvDistortion(0, 0) == 1.0 && cvDistortion(1, 0) == 2.0 && cvDistortion(2, 0) == 7.0
			  && cvDistortion(3, 0) == 8.0 && cvDistortion(4, 0) == 3.0 && cvDistortion(7, 0) == 6.0,
		  "distortion coefficients convert to OpenCV's order: k1, k2, p1, p2, then k3 to k6");
	check(distortionBack.k1 == 1.0 && distortionBack.k2 == 2.0 && distortionBack.k3 == 3.0 && distortionBack.k4 == 4.0
			  && distortionBack.k5 == 5.0 && distortionBack.k6 == 6.0 && distortionBack.p1 == 7.0
			  && distortionBack.p2 == 8.0,
		  "distortion coefficients survive a round trip through OpenCV");

	// GLM and the Mikan types
	const glm::mat4 glmFloatMat4(glmMat4);
	const MikanMatrix4f mikanMat4= glm_mat4_to_MikanMatrix4f(glmFloatMat4);
	check(mikanMat4.x1 == glmFloatMat4[0][1] && mikanMat4.y0 == glmFloatMat4[1][0] && mikanMat4.w2 == glmFloatMat4[3][2]
			  && MikanMatrix4f_to_glm_mat4(mikanMat4) == glmFloatMat4,
		  "a 4x4 matrix converts from GLM to Mikan with x, y, z and w as its columns, and back");

	check(MikanVector3d_to_glm_dvec3(mikanVec3d) == glmDVec3, "a double vector converts from Mikan to GLM");
	const MikanVector3f mikanVec3f= glm_vec3_to_MikanVector3f(glm::vec3(1.f, 2.f, 3.f));
	check(mikanVec3f.z == 3.f && MikanVector3f_to_glm_vec3(mikanVec3f) == glm::vec3(1.f, 2.f, 3.f),
		  "a float vector converts from GLM to Mikan and back");

	const glm::quat glmQuat(0.5f, -0.5f, 0.5f, 0.5f);
	const MikanQuatf mikanQuatf= glm_quat_to_MikanQuatf(glmQuat);
	check(mikanQuatf.w == 0.5f && mikanQuatf.x == -0.5f && MikanQuatf_to_glm_quat(mikanQuatf) == glmQuat,
		  "a float quaternion converts from GLM to Mikan and back with w kept first");
	check(MikanQuatd_to_glm_dquat(mikanQuatd) == glmDQuat && MikanQuatd_to_glm_quat(mikanQuatd) == glmQuat,
		  "a double quaternion converts from Mikan to GLM in both precisions");

	// Euler angles do not round trip as numbers in general, so the comparison
	// is on the orientation they stand for
	MikanRotator3f rotator;
	rotator.x_angle= 10.f;
	rotator.y_angle= 20.f;
	rotator.z_angle= 30.f;
	const glm::quat rotatorQuat= MikanRotator3f_to_glm_quat(rotator);
	const glm::quat rotatorQuatBack= MikanRotator3f_to_glm_quat(glm_quat_to_MikanRotator3f(rotatorQuat));
	check(isSameOrientation(glm::dot(rotatorQuat, rotatorQuatBack)),
		  "a rotator in degrees converts to a quaternion and back to the same orientation");
	rotator.y_angle= 0.f;
	rotator.z_angle= 0.f;
	rotator.x_angle= 90.f;
	check(glm_vec3_is_nearly_equal(MikanRotator3f_to_glm_quat(rotator) * glm::vec3(0.f, 1.f, 0.f),
								   glm::vec3(0.f, 0.f, 1.f), 1e-5f),
		  "a rotator's x angle is a right-handed turn about x, in degrees");

	MikanTransform mikanTransform;
	mikanTransform.position= {1.f, 2.f, 3.f};
	mikanTransform.rotation= mikanQuatf;
	mikanTransform.scale= {4.f, 5.f, 6.f};
	const GlmTransform glmTransform= MikanTransform_to_glm_transform(mikanTransform);
	const MikanTransform mikanTransformBack= glm_transform_to_MikanTransform(glmTransform);
	check(glmTransform.getPosition() == glm::vec3(1.f, 2.f, 3.f) && glmTransform.getRotation() == glmQuat
			  && glmTransform.getScale() == glm::vec3(4.f, 5.f, 6.f),
		  "a Mikan transform converts to GLM with its position, rotation and scale kept apart");
	check(mikanTransformBack.position.z == 3.f && mikanTransformBack.rotation.x == -0.5f
			  && mikanTransformBack.scale.x == 4.f,
		  "a transform survives a round trip from Mikan through GLM");

	// The averages
	cv::Point2f averagePoint;
	check(opencv_point2f_compute_average({cv::Point2f(0.f, 0.f), cv::Point2f(2.f, 4.f)}, averagePoint)
			  && averagePoint == cv::Point2f(1.f, 2.f),
		  "the average of two points is their midpoint");
	check(!opencv_point2f_compute_average({}, averagePoint), "the average of no points fails");

	cv::Vec3d averageVec;
	check(opencv_vec3d_compute_average({cv::Vec3d(0.0, 0.0, 0.0), cv::Vec3d(2.0, 4.0, 6.0)}, averageVec)
			  && averageVec == cv::Vec3d(1.0, 2.0, 3.0),
		  "the average of two vectors is their midpoint");
	check(!opencv_vec3d_compute_average({}, averageVec), "the average of no vectors fails");

	// Three or more samples go through an eigen decomposition, which reads a
	// sample and its negation as the same orientation
	const cv::Quatd sample(0.5, -0.5, 0.5, 0.5);
	cv::Quatd averageQuat;
	check(opencv_quaternion_compute_average({sample}, averageQuat) && isSameOrientation(averageQuat.dot(sample)),
		  "the average of one quaternion is that quaternion");
	check(opencv_quaternion_compute_average({sample, sample}, averageQuat)
			  && isSameOrientation(averageQuat.dot(sample)),
		  "the average of a quaternion with itself is that quaternion");
	check(opencv_quaternion_compute_average({sample, -sample, sample, sample}, averageQuat)
			  && isSameOrientation(averageQuat.dot(sample)),
		  "the average of one orientation sampled four times, once negated, is that orientation");
	check(!opencv_quaternion_compute_average({}, averageQuat), "the average of no quaternions fails");
}

// Where a camera sees object points under a pose. The points are single
// precision, as the image points are: OpenCV sizes its output from its input.
t_opencv_point2d_list projectThroughPinhole(const t_opencv_point3d_list& objectPoints, const cv::Matx33d& rotation,
											const cv::Vec3d& translation, const cv::Matx33d& cameraMatrix,
											const cv::Mat& distortion)
{
	cv::Vec3d rvec;
	cv::Rodrigues(rotation, rvec);

	t_opencv_point2d_list imagePoints;
	cv::projectPoints(objectPoints, rvec, translation, cameraMatrix, distortion, imagePoints);
	return imagePoints;
}

// The camera math: the lens solve against a synthetic board, the pose solves
// against known poses, and the places where OpenCV's camera frame and pixel
// rows meet OpenGL's.
void checkCameraMath()
{
	const float epsilon= 1e-4f;
	const int frameWidth= 640;
	const int frameHeight= 480;

	// The default lens puts its principal point at the frame's center, in the
	// matrix fields the reader takes it from
	MikanMonoIntrinsics defaultIntrinsics;
	createDefautMonoIntrinsics(frameWidth, frameHeight, defaultIntrinsics);
	float focalX= 0.f, focalY= 0.f, principalX= 0.f, principalY= 0.f, skew= 0.f;
	extractCameraIntrinsicMatrixParameters(defaultIntrinsics.undistorted_camera_matrix, focalX, focalY, principalX,
										   principalY, skew);
	check(principalX == 320.f && principalY == 240.f && focalX > 0.f && focalY > 0.f && skew == 0.f,
		  "the default intrinsics hold a centered principal point where it is read from");

	// A pinhole with its principal point left of center and above it
	MikanMonoIntrinsics pinhole;
	createMonoIntrinsicsFromPinhole(frameWidth, frameHeight, 500.0, 510.0, 300.0, 200.0, pinhole);
	extractCameraIntrinsicMatrixParameters(pinhole.undistorted_camera_matrix, focalX, focalY, principalX, principalY,
										   skew);
	check(focalX == 500.f && focalY == 510.f && principalX == 300.f && principalY == 200.f,
		  "pinhole intrinsics hold the focal lengths and principal point they were given");
	check(is_double_nearly_equal(pinhole.hfov, glm::degrees(2.0 * atan(640.0 / 1000.0)), 1e-9),
		  "pinhole intrinsics derive the horizontal field of view from the focal length");

	// Pixel rows count down from the top of the image and OpenGL's y runs up, so
	// a principal point above center has to land above center on screen
	glm::mat4 projection;
	int viewport[4]= {-1, -1, -1, -1};
	computeOpenGLProjMatFromCameraIntrinsics(pinhole, projection, viewport);
	const glm::vec4 axisClip= projection * glm::vec4(0.f, 0.f, -1.f, 1.f);
	check(is_nearly_equal(axisClip.x / axisClip.w, 2.f * 300.f / 640.f - 1.f, epsilon)
			  && is_nearly_equal(axisClip.y / axisClip.w, 2.f * 280.f / 480.f - 1.f, epsilon),
		  "the GL projection draws the optical axis at the principal point, with the pixel row flipped");
	check(viewport[0] == 0 && viewport[1] == 0 && viewport[2] == frameWidth && viewport[3] == frameHeight,
		  "the GL projection reports the frame as its viewport");

	MikanStereoIntrinsics stereo;
	stereo.pixel_width= frameWidth;
	stereo.pixel_height= frameHeight;
	stereo.znear= 0.1;
	stereo.zfar= 20.0;
	stereo.left_camera_matrix= pinhole.undistorted_camera_matrix;
	stereo.right_camera_matrix= defaultIntrinsics.undistorted_camera_matrix;
	glm::mat4 leftProjection, rightProjection;
	computeOpenGLProjMatFromCameraIntrinsics(stereo, eStereoIntrinsicsSide::left, leftProjection);
	computeOpenGLProjMatFromCameraIntrinsics(stereo, eStereoIntrinsicsSide::right, rightProjection);
	const glm::vec4 leftAxisClip= leftProjection * glm::vec4(0.f, 0.f, -1.f, 1.f);
	const glm::vec4 rightAxisClip= rightProjection * glm::vec4(0.f, 0.f, -1.f, 1.f);
	check(is_nearly_equal(leftAxisClip.x / leftAxisClip.w, 2.f * 300.f / 640.f - 1.f, epsilon)
			  && is_nearly_equal(rightAxisClip.x / rightAxisClip.w, 0.f, epsilon),
		  "the stereo GL projection takes the camera matrix of the side asked for");

	// A camera at the origin looks down -Z, and a pixel above the principal
	// point is a ray that climbs
	glm::vec3 rayStart, rayDirection;
	computeCameraRayAtPixel(pinhole, glm::mat4(1.f), glm::vec2(300.f, 200.f), rayStart, rayDirection);
	check(glm_vec3_is_nearly_equal(rayStart, glm::vec3(0.f), epsilon)
			  && glm_vec3_is_nearly_equal(rayDirection, glm::vec3(0.f, 0.f, -1.f), epsilon),
		  "the ray through the principal point runs down the camera's -Z");
	computeCameraRayAtPixel(pinhole, glm::mat4(1.f), glm::vec2(800.f, 200.f), rayStart, rayDirection);
	check(glm_vec3_is_nearly_equal(rayDirection, glm::normalize(glm::vec3(1.f, 0.f, -1.f)), epsilon),
		  "a pixel one focal length right of the principal point is a ray 45 degrees to the right");
	computeCameraRayAtPixel(pinhole, glm::mat4(1.f), glm::vec2(300.f, -310.f), rayStart, rayDirection);
	check(glm_vec3_is_nearly_equal(rayDirection, glm::normalize(glm::vec3(0.f, 1.f, -1.f)), epsilon),
		  "a pixel one focal length above the principal point is a ray 45 degrees up");

	// A pose out of a solve is in OpenCV's camera frame and millimeters. In
	// OpenGL's frame and meters, y and z change sign.
	glm::dmat4 glmPose;
	convertOpenCVCameraRelativePoseToGLMMat(cv::Quatd(1.0, 0.0, 0.0, 0.0), cv::Vec3d(100.0, 200.0, 300.0), glmPose);
	check(glm_vec3_is_nearly_equal(glm::vec3(glmPose[3]), glm::vec3(0.1f, -0.2f, -0.3f), epsilon)
			  && glm_vec3_is_nearly_equal(glm::vec3(glmPose[0]), glm::vec3(1.f, 0.f, 0.f), epsilon)
			  && glm_vec3_is_nearly_equal(glm::vec3(glmPose[1]), glm::vec3(0.f, 1.f, 0.f), epsilon)
			  && glm_vec3_is_nearly_equal(glm::vec3(glmPose[2]), glm::vec3(0.f, 0.f, 1.f), epsilon),
		  "an OpenCV camera relative pose converts to OpenGL's frame in meters");

	// A flat board of 8 by 5 points, 30 mm apart, with ids in row-major order
	const int boardCols= 8;
	const int boardRows= 5;
	OpenCVCalibrationGeometry board;
	for (int row= 0; row < boardRows; ++row)
	{
		for (int col= 0; col < boardCols; ++col)
		{
			board.points.push_back(cv::Point3f(30.f * col, 30.f * row, 0.f));
		}
	}
	const int boardPointCount= boardCols * boardRows;

	t_opencv_point3d_list selectedPoints;
	check(selectCalibrationGeometryPoints(board, {0, 9, 39}, selectedPoints) && selectedPoints.size() == 3
			  && selectedPoints[1] == cv::Point3f(30.f, 30.f, 0.f)
			  && selectedPoints[2] == cv::Point3f(210.f, 120.f, 0.f),
		  "geometry points are selected by id, in the order of the ids");
	check(!selectCalibrationGeometryPoints(board, {0, boardPointCount}, selectedPoints),
		  "selecting an id the geometry does not have fails");

	// The board's pose from its points, through the general solve
	const cv::Matx33d pinholeMatrix(500.0, 0.0, 300.0, 0.0, 510.0, 200.0, 0.0, 0.0, 1.0);
	const cv::Mat noDistortion= cv::Mat::zeros(1, 8, CV_64F);
	cv::Matx33d boardRotation;
	cv::Rodrigues(cv::Vec3d(0.2, -0.1, 0.05), boardRotation);
	const cv::Vec3d boardTranslation(-100.0, -60.0, 500.0);
	const t_opencv_point2d_list boardImagePoints=
		projectThroughPinhole(board.points, boardRotation, boardTranslation, pinholeMatrix, noDistortion);
	cv::Quatd solvedOrientation;
	cv::Vec3d solvedPositionMM;
	double meanError= -1.0;
	check(computeOpenCVCameraRelativePatternTransform(pinhole, boardImagePoints, board.points, solvedOrientation,
													  solvedPositionMM, &meanError)
			  && cv::norm(solvedPositionMM - boardTranslation) < 1.0 && meanError >= 0.0 && meanError < 0.1
			  && isSameOrientation(solvedOrientation.dot(cv::Quatd::createFromRotMat(boardRotation))),
		  "the pattern pose solve recovers a board's pose from its image points");
	check(!computeOpenCVCameraRelativePatternTransform(pinhole, boardImagePoints, selectedPoints, solvedOrientation,
													   solvedPositionMM),
		  "the pattern pose solve fails when the point lists differ in length");

	// A square marker lies on its own XZ plane with +Z toward its top edge, and
	// its corners come in the detector's order: top left, then clockwise. Seen
	// from the front, its +X is the camera's +X and its +Z is the camera's -Y.
	const float markerHalf= 50.f;
	const t_opencv_point3d_list markerCorners= {
		cv::Point3f(-markerHalf, 0.f, markerHalf), cv::Point3f(markerHalf, 0.f, markerHalf),
		cv::Point3f(markerHalf, 0.f, -markerHalf), cv::Point3f(-markerHalf, 0.f, -markerHalf)};
	const cv::Matx33d markerFacingCamera(1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0);
	cv::Matx33d nearTilt;
	cv::Rodrigues(cv::Vec3d(0.5, 0.35, 0.0), nearTilt);
	const cv::Matx33d nearMarkerRotation= nearTilt * markerFacingCamera;
	const cv::Vec3d nearMarkerTranslation(20.0, -10.0, 400.0);
	const t_opencv_point2d_list nearMarkerImagePoints=
		projectThroughPinhole(markerCorners, nearMarkerRotation, nearMarkerTranslation, pinholeMatrix, noDistortion);
	double ambiguityRatio= 0.0;
	check(computeOpenCVCameraRelativeSquareMarkerTransform(pinhole, nearMarkerImagePoints, 2.0 * markerHalf,
														   solvedOrientation, solvedPositionMM, &meanError,
														   &ambiguityRatio)
			  && ambiguityRatio >= k_squareMarkerMinAmbiguityRatio
			  && cv::norm(solvedPositionMM - nearMarkerTranslation) < 1.0
			  && isSameOrientation(solvedOrientation.dot(cv::Quatd::createFromRotMat(nearMarkerRotation))),
		  "the square marker solve recovers a tilted marker's pose in the marker finders' frame");

	// Far away and nearly face on, with its corners known only to the pixel, a
	// square's tilt one way fits no better than its tilt the other way
	cv::Matx33d farTilt;
	cv::Rodrigues(cv::Vec3d(0.09, 0.0, 0.0), farTilt);
	t_opencv_point2d_list farMarkerImagePoints= projectThroughPinhole(
		markerCorners, farTilt * markerFacingCamera, cv::Vec3d(0.0, 0.0, 3000.0), pinholeMatrix, noDistortion);
	for (cv::Point2f& imagePoint : farMarkerImagePoints)
		imagePoint= cv::Point2f(std::round(imagePoint.x), std::round(imagePoint.y));
	ambiguityRatio= -1.0;
	check(!computeOpenCVCameraRelativeSquareMarkerTransform(pinhole, farMarkerImagePoints, 2.0 * markerHalf,
															solvedOrientation, solvedPositionMM, nullptr,
															&ambiguityRatio)
			  && ambiguityRatio >= 0.0 && ambiguityRatio < k_squareMarkerMinAmbiguityRatio,
		  "the square marker solve refuses a pose whose mirror fits as well");
	check(!computeOpenCVCameraRelativeSquareMarkerTransform(pinhole, boardImagePoints, 2.0 * markerHalf,
															solvedOrientation, solvedPositionMM),
		  "the square marker solve fails without exactly four corners");

	// The lens solve. The principal point is the one the solve pins, and only
	// the first two radial terms are free, so the true lens has only those.
	const double trueFocal= 600.0;
	const double trueK1= -0.1;
	const double trueK2= 0.02;
	const cv::Matx33d lensMatrix(trueFocal, 0.0, (frameWidth - 1) * 0.5, 0.0, trueFocal, (frameHeight - 1) * 0.5, 0.0,
								 0.0, 1.0);
	cv::Mat lensDistortion= cv::Mat::zeros(1, 8, CV_64F);
	lensDistortion.at<double>(0, 0)= trueK1;
	lensDistortion.at<double>(0, 1)= trueK2;

	const int viewCount= 8;
	std::vector<t_opencv_point2d_list> viewImagePoints;
	std::vector<t_opencv_pointID_list> viewPointIDs;
	t_opencv_pointID_list allPointIDs;
	for (int pointID= 0; pointID < boardPointCount; ++pointID)
		allPointIDs.push_back(pointID);
	for (int viewIndex= 0; viewIndex < viewCount; ++viewIndex)
	{
		// The board tilted a different way and held at a different distance in each view
		cv::Matx33d viewRotation;
		cv::Rodrigues(cv::Vec3d(0.35 * sin(1.3 * viewIndex), 0.35 * cos(0.9 * viewIndex + 0.5), 0.1 * viewIndex),
					  viewRotation);
		const cv::Vec3d viewTranslation(-105.0 + 15.0 * sin((double)viewIndex), -60.0 + 10.0 * cos(2.0 * viewIndex),
										450.0 + 40.0 * viewIndex);
		viewImagePoints.push_back(
			projectThroughPinhole(board.points, viewRotation, viewTranslation, lensMatrix, lensDistortion));
		viewPointIDs.push_back(allPointIDs);
	}

	MikanMonoIntrinsics solvedIntrinsics;
	double reprojectionError= -1.0;
	std::vector<double> viewErrors;
	bool bSolved= computeMonoLensCameraCalibration(frameWidth, frameHeight, board, viewImagePoints, viewPointIDs,
												   solvedIntrinsics, reprojectionError, &viewErrors);
	check(bSolved && reprojectionError >= 0.0 && reprojectionError < 0.05
			  && is_double_nearly_equal(solvedIntrinsics.distorted_camera_matrix.x0, trueFocal, 0.01 * trueFocal)
			  && is_double_nearly_equal(solvedIntrinsics.distortion_coefficients.k1, trueK1, 0.02)
			  && solvedIntrinsics.distortion_coefficients.k6 == 0.0 && solvedIntrinsics.hfov > 20.0
			  && solvedIntrinsics.hfov < 160.0,
		  "the lens solve recovers a synthetic lens from whole boards, with k6 left at zero");
	bool bViewErrorsSmall= (int)viewErrors.size() == viewCount;
	for (const double viewError : viewErrors)
		bViewErrorsSmall= bViewErrorsSmall && viewError >= 0.0 && viewError < 0.05;
	check(bViewErrorsSmall, "the lens solve reports a small reprojection error for each view");

	// Views that saw only some of the corners. A solve that paired them with
	// the whole board, in order, would be fitting the wrong points.
	std::vector<t_opencv_point2d_list> partialImagePoints= viewImagePoints;
	std::vector<t_opencv_pointID_list> partialPointIDs= viewPointIDs;
	for (int viewIndex= 0; viewIndex < viewCount; viewIndex+= 2)
	{
		partialImagePoints[viewIndex].clear();
		partialPointIDs[viewIndex].clear();
		for (int pointID= 0; pointID < boardPointCount; ++pointID)
		{
			if (pointID % 3 == viewIndex % 3)
				continue;

			partialImagePoints[viewIndex].push_back(viewImagePoints[viewIndex][pointID]);
			partialPointIDs[viewIndex].push_back(pointID);
		}
	}
	bSolved= computeMonoLensCameraCalibration(frameWidth, frameHeight, board, partialImagePoints, partialPointIDs,
											  solvedIntrinsics, reprojectionError);
	check(bSolved && reprojectionError < 0.05
			  && is_double_nearly_equal(solvedIntrinsics.distorted_camera_matrix.x0, trueFocal, 0.01 * trueFocal),
		  "the lens solve matches corners by id, so partial boards solve as well as whole ones");

	// A view with fewer than six corners, or with ids that do not pair with its
	// points, is left out, and a solve with nothing left fails
	std::vector<t_opencv_point2d_list> sparseImagePoints;
	std::vector<t_opencv_pointID_list> sparsePointIDs;
	for (int viewIndex= 0; viewIndex < viewCount; ++viewIndex)
	{
		sparseImagePoints.push_back(
			t_opencv_point2d_list(viewImagePoints[viewIndex].begin(), viewImagePoints[viewIndex].begin() + 5));
		sparsePointIDs.push_back({0, 1, 2, 3, 4});
	}
	check(!computeMonoLensCameraCalibration(frameWidth, frameHeight, board, sparseImagePoints, sparsePointIDs,
											solvedIntrinsics, reprojectionError),
		  "the lens solve fails when every view has too few corners");
	check(!computeMonoLensCameraCalibration(frameWidth, frameHeight, board, viewImagePoints, sparsePointIDs,
											solvedIntrinsics, reprojectionError),
		  "the lens solve fails when no view's ids pair with its points");

	// A board that is not flat is input OpenCV refuses by throwing, which the
	// solve has to turn into a failure
	OpenCVCalibrationGeometry bentBoard= board;
	for (int pointID= 0; pointID < boardPointCount; ++pointID)
		bentBoard.points[pointID].z= 5.f * (pointID % boardCols);
	check(!computeMonoLensCameraCalibration(frameWidth, frameHeight, bentBoard, viewImagePoints, viewPointIDs,
											solvedIntrinsics, reprojectionError),
		  "the lens solve fails, and does not throw, on a board OpenCV cannot solve");

	// One view with its corners found in the wrong places, in a way no board
	// pose explains
	const int corruptedViewIndex= 3;
	std::vector<t_opencv_point2d_list> corruptedImagePoints= viewImagePoints;
	for (int pointID= 0; pointID < boardPointCount; ++pointID)
	{
		const float offset= (pointID % 2 == 0) ? 4.f : -4.f;
		corruptedImagePoints[corruptedViewIndex][pointID]+= cv::Point2f(offset, -offset);
	}
	std::vector<DroppedCalibrationView> droppedViews;
	bSolved= computeMonoLensCameraCalibrationWithoutOutliers(frameWidth, frameHeight, board, corruptedImagePoints,
															 viewPointIDs, solvedIntrinsics, reprojectionError,
															 droppedViews, viewErrors);
	check(bSolved && droppedViews.size() == 1 && droppedViews[0].viewIndex == corruptedViewIndex
			  && droppedViews[0].reprojectionError > k_maxViewReprojectionError
			  && (int)viewErrors.size() == viewCount - 1 && reprojectionError < 0.05
			  && is_double_nearly_equal(solvedIntrinsics.distorted_camera_matrix.x0, trueFocal, 0.01 * trueFocal),
		  "the outlier dropping lens solve leaves out the one bad view and solves the rest");
	bSolved=
		computeMonoLensCameraCalibrationWithoutOutliers(frameWidth, frameHeight, board, viewImagePoints, viewPointIDs,
														solvedIntrinsics, reprojectionError, droppedViews, viewErrors);
	check(bSolved && droppedViews.empty() && (int)viewErrors.size() == viewCount,
		  "the outlier dropping lens solve keeps every view of a clean set");

	// A lens from numbers off a table or a box
	MikanMonoIntrinsics nominalIntrinsics;
	check(createNominalMonoIntrinsics(frameWidth, frameHeight, 78.0, nominalIntrinsics)
			  && is_double_nearly_equal(nominalIntrinsics.undistorted_camera_matrix.x0, 400.0 / tan(glm::radians(39.0)),
										1.0)
			  && is_double_nearly_equal(nominalIntrinsics.undistorted_camera_matrix.z0, 320.0, 1.0),
		  "nominal intrinsics take their focal length from the field of view across the diagonal");
	check(!createNominalMonoIntrinsics(frameWidth, frameHeight, 180.0, nominalIntrinsics)
			  && !createMonoIntrinsics(frameWidth, frameHeight, 20.0, 20.0, 320.0, 240.0, MikanDistortionCoefficients(),
									   nominalIntrinsics),
		  "intrinsics outside the plausible field of view are refused");
}

// The pattern finders, on boards and markers OpenCV renders. A rendered board
// faces the camera squarely, so its distance follows from the lens and how
// large a square came out, and its axes are the camera's.
void checkPatternFinders()
{
	// A set of corners is usable when there are enough of them and they reach
	// across the board both ways
	const int cornerRows= 7;
	const int cornerCols= 10;
	const int cornerCount= cornerRows * cornerCols;
	t_opencv_pointID_list allCornerIDs;
	for (int cornerID= 0; cornerID < cornerCount; ++cornerID)
		allCornerIDs.push_back(cornerID);
	const t_opencv_pointID_list oneMissing(allCornerIDs.begin(), allCornerIDs.end() - 1);
	const t_opencv_pointID_list threeRows(allCornerIDs.begin(), allCornerIDs.begin() + 3 * cornerCols);
	t_opencv_pointID_list everyOther;
	for (int cornerID= 0; cornerID < cornerCount; cornerID+= 2)
		everyOther.push_back(cornerID);
	check(isCharucoCornerSetUsable(allCornerIDs, cornerRows, cornerCols, cornerCount)
			  && !isCharucoCornerSetUsable(oneMissing, cornerRows, cornerCols, cornerCount)
			  && isCharucoCornerSetUsable(oneMissing, cornerRows, cornerCols, 24),
		  "a corner set one short of the board is usable only under a rule that asks for fewer");
	check(!isCharucoCornerSetUsable(threeRows, cornerRows, cornerCols, 24)
			  && isCharucoCornerSetUsable(everyOther, cornerRows, cornerCols, 24)
			  && !isCharucoCornerSetUsable({}, cornerRows, cornerCols, 1),
		  "corners bunched in a few rows are refused, and corners spread across the board are not");

	OpenCVCalibrationGeometry lensGeometry, solvePnPGeometry;
	OpenGLCalibrationGeometry openGLGeometry;
	buildCharucoBoardGeometry(cornerRows + 1, cornerCols + 1, 16.f, lensGeometry, solvePnPGeometry, openGLGeometry);
	check((int)solvePnPGeometry.points.size() == cornerCount
			  && solvePnPGeometry.points[cornerCols + 2] == cv::Point3f(32.f, 0.f, -16.f)
			  && lensGeometry.points[cornerCols + 2] == cv::Point3f(32.f, 16.f, 0.f)
			  && glm_vec3_is_nearly_equal(openGLGeometry.points[cornerCols + 2], glm::vec3(0.032f, 0.f, 0.016f), 1e-6f),
		  "Charuco board geometry numbers its corners row by row, in each of its three layouts");

	// A Charuco board of 11 by 8 squares, 16 mm each, filling most of the frame
	const int frameWidth= 1100;
	const int frameHeight= 800;
	const float focalLength= 900.f;
	const float squareLengthMM= 16.f;
	MikanMonoIntrinsics intrinsics;
	createMonoIntrinsicsFromPinhole(frameWidth, frameHeight, focalLength, focalLength, frameWidth * 0.5,
									frameHeight * 0.5, intrinsics);
	const cv::aruco::Dictionary dictionary= cv::aruco::getPredefinedDictionary(cv::aruco::DICT_6X6_250);
	const cv::aruco::CharucoBoard board(cv::Size(cornerCols + 1, cornerRows + 1), 0.016f, 0.012f, dictionary);
	cv::Mat boardFrame;
	board.generateImage(cv::Size(frameWidth, frameHeight), boardFrame, 180, 1);

	CalibrationPatternFinder_Charuco charucoFinder(frameWidth, frameHeight, cornerCols + 1, cornerRows + 1,
												   squareLengthMM, 12.f, eCharucoDictionaryType::DICT_6X6);
	check(!charucoFinder.findNewCalibrationPattern(), "a finder with no frame finds nothing");
	charucoFinder.setGrayscaleFrame(&boardFrame);
	glm::dmat4 boardPose(1.0);
	check(!charucoFinder.estimateNewCalibrationPatternPose(boardPose), "a finder with no intrinsics solves no pose");

	t_opencv_point2d_list currentPoints;
	t_opencv_pointID_list capturedIDs;
	cv::Point2f boundingQuad[4];
	check(charucoFinder.findNewCalibrationPattern() && charucoFinder.getCornerCount() == cornerCount
			  && charucoFinder.getLastDetectedCornerCount() == cornerCount
			  && charucoFinder.getCurrentCalibrationPattern(currentPoints, boundingQuad)
			  && (int)currentPoints.size() == cornerCount,
		  "the Charuco finder finds every corner of a whole board");
	check(!charucoFinder.getDetectedMarkerIds().empty()
			  && charucoFinder.getDetectedMarkerIds().size() == charucoFinder.getDetectedMarkerCorners().size(),
		  "the Charuco finder lists the markers it found, each with its id");

	// Reading the detection is not capturing it: only a capture has to be moved away from
	const float minSeparation= 50.f;
	check(charucoFinder.findNewCalibrationPattern(minSeparation)
			  && charucoFinder.getCurrentCalibrationPattern(currentPoints, boundingQuad)
			  && charucoFinder.findNewCalibrationPattern(minSeparation),
		  "reading the current pattern does not commit it as a capture");
	t_opencv_point2d_list capturedPoints;
	check(charucoFinder.fetchLastFoundCalibrationPattern(capturedPoints, capturedIDs, boundingQuad)
			  && (int)capturedIDs.size() == cornerCount && capturedIDs[0] == 0
			  && capturedIDs[cornerCount - 1] == cornerCount - 1
			  && !charucoFinder.findNewCalibrationPattern(minSeparation),
		  "a captured board has to move before it is found again");
	cv::Mat shiftedFrame;
	const cv::Mat shiftRight= (cv::Mat_<double>(2, 3) << 1, 0, 150, 0, 1, 0);
	cv::warpAffine(boardFrame, shiftedFrame, shiftRight, boardFrame.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT,
				   cv::Scalar(255));
	charucoFinder.setGrayscaleFrame(&shiftedFrame);
	check(charucoFinder.findNewCalibrationPattern(minSeparation),
		  "a board moved past the minimum distance is found again");

	// The pose of the unmoved board, which places the board's OpenGL layout:
	// its first corner at the origin, its columns along +X and its rows along
	// +Z. Seen squarely, the columns run along the camera's +X and the rows
	// run down the image, which is the camera's -Y.
	CalibrationPatternFinder_Charuco poseFinder(frameWidth, frameHeight, cornerCols + 1, cornerRows + 1, squareLengthMM,
												12.f, eCharucoDictionaryType::DICT_6X6);
	poseFinder.setGrayscaleFrame(&boardFrame);
	poseFinder.setCameraIntrinsics(intrinsics);
	const float squarePixels= (float)cv::norm(capturedPoints[1] - capturedPoints[0]);
	const float boardDistanceM= focalLength * squareLengthMM / squarePixels * k_millimeters_to_meters;
	const glm::vec3 originCornerM((capturedPoints[0].x - frameWidth * 0.5f) / focalLength * boardDistanceM,
								  -(capturedPoints[0].y - frameHeight * 0.5f) / focalLength * boardDistanceM,
								  -boardDistanceM);
	check(poseFinder.estimateNewCalibrationPatternPose(boardPose)
			  && glm_vec3_is_nearly_equal(glm::vec3(boardPose[3]), originCornerM, 0.01f * boardDistanceM)
			  && glm_vec3_is_nearly_equal(glm::vec3(boardPose[0]), glm::vec3(1.f, 0.f, 0.f), 0.02f)
			  && glm_vec3_is_nearly_equal(glm::vec3(boardPose[2]), glm::vec3(0.f, -1.f, 0.f), 0.02f),
		  "the Charuco finder solves the board's pose in OpenGL's camera frame, in meters");

	// Something lying across the right third of the board
	cv::Mat partFrame= boardFrame.clone();
	cv::rectangle(partFrame, cv::Rect(660, 0, frameWidth - 660, frameHeight), cv::Scalar(128), cv::FILLED);
	poseFinder.setGrayscaleFrame(&partFrame);
	check(!poseFinder.findNewCalibrationPattern() && poseFinder.getLastDetectedCornerCount() > 0
			  && poseFinder.getLastDetectedCornerCount() < cornerCount,
		  "a board seen in part is refused by default");
	poseFinder.acceptPartialBoards();
	glm::dmat4 partPose(1.0);
	check(poseFinder.estimateNewCalibrationPatternPose(partPose)
			  && glm_vec3_is_nearly_equal(glm::vec3(partPose[3]), glm::vec3(boardPose[3]), 0.002f),
		  "a finder that accepts partial boards solves the whole board's pose from part of it");

	// Only the board's left end showing: enough rows, too few columns
	cv::Mat endFrame= boardFrame.clone();
	cv::rectangle(endFrame, cv::Rect(400, 0, frameWidth - 400, frameHeight), cv::Scalar(128), cv::FILLED);
	poseFinder.setGrayscaleFrame(&endFrame);
	check(!poseFinder.findNewCalibrationPattern(), "corners at one end of the board are refused even in part");

	// Two markers, each drawn where a camera would see it under a known pose.
	// Both are tilted to the image plane, as a real marker always is: OpenCV's
	// square solve has no stable answer for a square exactly parallel to it.
	const int markerFrameWidth= 1600;
	const int markerFrameHeight= 1200;
	const float markerLengthMM= 100.f;
	const float markerHalf= 0.5f * markerLengthMM;
	const int markerPixels= 200;
	MikanMonoIntrinsics markerIntrinsics;
	createMonoIntrinsicsFromPinhole(markerFrameWidth, markerFrameHeight, focalLength, focalLength,
									markerFrameWidth * 0.5, markerFrameHeight * 0.5, markerIntrinsics);
	const cv::Matx33d markerCameraMatrix(focalLength, 0.0, markerFrameWidth * 0.5, 0.0, focalLength,
										 markerFrameHeight * 0.5, 0.0, 0.0, 1.0);
	// A marker lies on its own XZ plane with +Z toward its top edge, and its
	// corners run clockwise from the top left, as the pixels of its image do
	const t_opencv_point3d_list markerCorners= {
		cv::Point3f(-markerHalf, 0.f, markerHalf), cv::Point3f(markerHalf, 0.f, markerHalf),
		cv::Point3f(markerHalf, 0.f, -markerHalf), cv::Point3f(-markerHalf, 0.f, -markerHalf)};
	const t_opencv_point2d_list markerImageCorners= {cv::Point2f(0.f, 0.f), cv::Point2f((float)markerPixels, 0.f),
													 cv::Point2f((float)markerPixels, (float)markerPixels),
													 cv::Point2f(0.f, (float)markerPixels)};
	const cv::Matx33d markerFacingCamera(1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0);
	const auto drawMarker= [&](int markerID, const cv::Vec3d& tilt, const cv::Vec3d& positionMM, cv::Mat& frame)
	{
		cv::Matx33d tiltRotation;
		cv::Rodrigues(tilt, tiltRotation);
		const t_opencv_point2d_list frameCorners=
			projectThroughPinhole(markerCorners, tiltRotation * markerFacingCamera, positionMM, markerCameraMatrix,
								  cv::Mat::zeros(1, 8, CV_64F));

		cv::Mat markerImage, drawnFrame;
		cv::aruco::generateImageMarker(dictionary, markerID, markerPixels, markerImage, 1);
		cv::warpPerspective(markerImage, drawnFrame, cv::getPerspectiveTransform(markerImageCorners, frameCorners),
							frame.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(255));
		// Both are black on white, so the darker pixel of the two is the one drawn
		cv::min(frame, drawnFrame, frame);
	};

	const cv::Vec3d wantedMarkerPositionMM(225.0, -125.0, 450.0);
	cv::Mat wallFrame(markerFrameHeight, markerFrameWidth, CV_8UC1, cv::Scalar(255));
	drawMarker(7, cv::Vec3d(0.5, 0.35, 0.0), wantedMarkerPositionMM, wallFrame);
	drawMarker(3, cv::Vec3d(-0.3, 0.4, 0.1), cv::Vec3d(-250.0, 150.0, 600.0), wallFrame);

	// OpenCV's camera frame to OpenGL's, millimeters to meters
	const glm::vec3 markerPositionM((float)wantedMarkerPositionMM[0] * k_millimeters_to_meters,
									-(float)wantedMarkerPositionMM[1] * k_millimeters_to_meters,
									-(float)wantedMarkerPositionMM[2] * k_millimeters_to_meters);

	CalibrationPatternFinder_Aruco arucoFinder(markerFrameWidth, markerFrameHeight, markerLengthMM, 7,
											   eCharucoDictionaryType::DICT_6X6);
	arucoFinder.setGrayscaleFrame(&wallFrame);
	arucoFinder.setCameraIntrinsics(markerIntrinsics);
	const std::vector<int>& detectedIDs= arucoFinder.getDetectedMarkerIds();
	check(arucoFinder.findNewCalibrationPattern() && arucoFinder.areCurrentImagePointsValid()
			  && arucoFinder.getCurrentCalibrationPattern(currentPoints, boundingQuad) && currentPoints.size() == 4
			  && detectedIDs.size() == 2 && arucoFinder.getDetectedMarkerCorners().size() == 2
			  && std::find(detectedIDs.begin(), detectedIDs.end(), 3) != detectedIDs.end()
			  && std::find(detectedIDs.begin(), detectedIDs.end(), 7) != detectedIDs.end(),
		  "the Aruco finder picks the wanted marker out of those it finds, and lists them all");
	glm::dmat4 markerPose(1.0);
	check(arucoFinder.estimateNewCalibrationPatternPose(markerPose)
			  && glm_vec3_is_nearly_equal(glm::vec3(markerPose[3]), markerPositionM, 0.005f),
		  "the Aruco finder solves the pose of a marker seen at an angle");
	glm::dmat4 imageMarkerPose(1.0);
	check(CalibrationPatternFinder_Aruco::estimateMarkerPoseInImage(wallFrame, markerIntrinsics, markerLengthMM, 7,
																	eCharucoDictionaryType::DICT_6X6, imageMarkerPose)
			  && imageMarkerPose == markerPose,
		  "a marker's pose from a still image is the pose the finder solves from the same pixels");

	CalibrationPatternFinder_Aruco absentFinder(markerFrameWidth, markerFrameHeight, markerLengthMM, 9,
												eCharucoDictionaryType::DICT_6X6);
	absentFinder.setGrayscaleFrame(&wallFrame);
	absentFinder.setCameraIntrinsics(markerIntrinsics);
	check(absentFinder.findNewCalibrationPattern() && !absentFinder.areCurrentImagePointsValid()
			  && !absentFinder.estimateNewCalibrationPatternPose(markerPose)
			  && !CalibrationPatternFinder_Aruco::estimateMarkerPoseInImage(
				  wallFrame, markerIntrinsics, markerLengthMM, 9, eCharucoDictionaryType::DICT_6X6, imageMarkerPose),
		  "a marker that is not in view gives no points and no pose, whatever else is");

	// The chessboard a phone shows, 10 by 5 squares, centered in the frame
	const CalibrationPatternDesc phoneBoard= CalibrationPatternFinder_Chessboard::makePhoneBoardDesc();
	const int phoneSquarePixels= 80;
	cv::Mat phoneFrame(frameHeight, frameWidth, CV_8UC1, cv::Scalar(255));
	const int phoneBoardLeft= (frameWidth - phoneBoard.cols * phoneSquarePixels) / 2;
	const int phoneBoardTop= (frameHeight - phoneBoard.rows * phoneSquarePixels) / 2;
	for (int row= 0; row < phoneBoard.rows; ++row)
	{
		for (int col= 0; col < phoneBoard.cols; ++col)
		{
			if ((row + col) % 2 == 0)
			{
				cv::rectangle(phoneFrame,
							  cv::Rect(phoneBoardLeft + col * phoneSquarePixels,
									   phoneBoardTop + row * phoneSquarePixels, phoneSquarePixels, phoneSquarePixels),
							  cv::Scalar(0), cv::FILLED);
			}
		}
	}

	const int phoneCornerCount= (phoneBoard.cols - 1) * (phoneBoard.rows - 1);
	std::unique_ptr<CalibrationPatternFinder> phoneFinder(
		CalibrationPatternFinder::createLensPatternFinder(phoneBoard, frameWidth, frameHeight));
	phoneFinder->setGrayscaleFrame(&phoneFrame);
	check(phoneFinder->getCalibrationPatternType() == eCalibrationPatternType::mode_chessboard
			  && phoneFinder->findNewCalibrationPattern()
			  && phoneFinder->getCurrentCalibrationPattern(currentPoints, boundingQuad)
			  && (int)currentPoints.size() == phoneCornerCount,
		  "the chessboard finder finds the inner corners of a phone board");
	check(phoneFinder->fetchLastFoundCalibrationPattern(capturedPoints, capturedIDs, boundingQuad)
			  && (int)capturedPoints.size() == phoneCornerCount,
		  "the chessboard finder captures the corners its second detector refines");

	// Turned half around, a chessboard looks the same with its corners in the
	// other order, which is not a board that moved
	cv::Mat turnedPhoneFrame;
	cv::rotate(phoneFrame, turnedPhoneFrame, cv::ROTATE_180);
	phoneFinder->setGrayscaleFrame(&turnedPhoneFrame);
	t_opencv_point2d_list turnedPoints;
	check(!phoneFinder->findNewCalibrationPattern(minSeparation), "a chessboard turned half around has not moved");
	check(phoneFinder->findNewCalibrationPattern()
			  && phoneFinder->getCurrentCalibrationPattern(turnedPoints, boundingQuad)
			  && phoneFinder->computeMeanPointDistance(currentPoints, turnedPoints) < 2.5f,
		  "the distance between a chessboard and itself turned half around is near zero");

	std::unique_ptr<CalibrationPatternFinder> lensCharucoFinder(
		CalibrationPatternFinder::createLensPatternFinder(CalibrationPatternDesc(), frameWidth, frameHeight));
	bool bMarkerPatternRefused= false;
	try
	{
		CalibrationPatternDesc markerPattern;
		markerPattern.type= eCalibrationPatternType::mode_aruco;
		delete CalibrationPatternFinder::createLensPatternFinder(markerPattern, frameWidth, frameHeight);
	}
	catch (const cv::Exception&)
	{
		bMarkerPatternRefused= true;
	}
	check(lensCharucoFinder->getCalibrationPatternType() == eCalibrationPatternType::mode_charuco
			  && bMarkerPatternRefused,
		  "the lens pattern factory builds a board finder and refuses a single marker");
}

void checkLensCalibrator()
{
	// A Charuco board of 11 by 8 squares, 16 mm each, seen through a pinhole lens
	const int frameWidth= 1280;
	const int frameHeight= 720;
	const double trueFocal= 900.0;
	const cv::Matx33d cameraMatrix(trueFocal, 0.0, frameWidth * 0.5, 0.0, trueFocal, frameHeight * 0.5, 0.0, 0.0, 1.0);
	const double boardWidthMM= 176.0;
	const double boardHeightMM= 128.0;
	const cv::Size boardImageSize(1100, 800);
	const cv::aruco::Dictionary dictionary= cv::aruco::getPredefinedDictionary(cv::aruco::DICT_6X6_250);
	const cv::aruco::CharucoBoard board(cv::Size(11, 8), 0.016f, 0.012f, dictionary);
	cv::Mat boardImage;
	board.generateImage(boardImageSize, boardImage, 0, 1);

	CalibrationPatternDesc pattern;
	pattern.type= eCalibrationPatternType::mode_charuco;
	pattern.cols= 11;
	pattern.rows= 8;
	pattern.squareLengthMM= 16.f;
	pattern.markerLengthMM= 12.f;
	pattern.dictionary= eCharucoDictionaryType::DICT_6X6;
	const int sampleCount= 12;

	// The board with its center at a place in front of the camera, turned by a
	// rotation vector. A board that faces the camera squarely has none.
	struct BoardPose
	{
		cv::Vec3d tilt;
		cv::Vec3d centerMM;
	};
	const auto drawBoard= [&](const BoardPose& pose)
	{
		const std::vector<cv::Point3d> boardCornersMM= {{-boardWidthMM * 0.5, -boardHeightMM * 0.5, 0.0},
														{boardWidthMM * 0.5, -boardHeightMM * 0.5, 0.0},
														{boardWidthMM * 0.5, boardHeightMM * 0.5, 0.0},
														{-boardWidthMM * 0.5, boardHeightMM * 0.5, 0.0}};
		std::vector<cv::Point2d> projectedCorners;
		cv::projectPoints(boardCornersMM, pose.tilt, pose.centerMM, cameraMatrix, cv::noArray(), projectedCorners);
		const std::vector<cv::Point2f> imageCorners= {{0.f, 0.f},
													  {(float)boardImageSize.width, 0.f},
													  {(float)boardImageSize.width, (float)boardImageSize.height},
													  {0.f, (float)boardImageSize.height}};
		std::vector<cv::Point2f> frameCorners;
		for (const cv::Point2d& corner : projectedCorners)
			frameCorners.push_back(cv::Point2f((float)corner.x, (float)corner.y));

		cv::Mat frame;
		cv::warpPerspective(boardImage, frame, cv::getPerspectiveTransform(imageCorners, frameCorners),
							cv::Size(frameWidth, frameHeight), cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(255));
		return frame;
	};

	// Eight places for a board that faces the camera, and four tilted boards
	const double boardDistanceMM= 380.0;
	std::vector<BoardPose> flatPoses;
	for (double centerY : {-60.0, 60.0})
	{
		for (double centerX : {-150.0, -50.0, 50.0, 150.0})
			flatPoses.push_back({cv::Vec3d(0.0, 0.0, 0.0), cv::Vec3d(centerX, centerY, boardDistanceMM)});
	}
	const std::vector<BoardPose> tiltedPoses= {{cv::Vec3d(0.0, 0.5, 0.0), cv::Vec3d(-40.0, 0.0, boardDistanceMM)},
											   {cv::Vec3d(0.0, -0.5, 0.0), cv::Vec3d(40.0, 0.0, boardDistanceMM)},
											   {cv::Vec3d(0.5, 0.0, 0.0), cv::Vec3d(0.0, -20.0, boardDistanceMM)},
											   {cv::Vec3d(-0.45, 0.2, 0.0), cv::Vec3d(0.0, 20.0, boardDistanceMM)}};

	// Frames arrive a twentieth of a second apart, so the third frame of a
	// board that has not moved is the first with a detection a baseline old
	int64_t frameSequence= 0;
	double frameTime= 100.0;
	const double frameInterval= 0.05;
	const auto feedFrame= [&](MonoLensDistortionCalibrator& calibrator, const cv::Mat& frame)
	{
		calibrator.update(frameSequence, frameTime, &frame);
		++frameSequence;
		frameTime+= frameInterval;
	};
	const auto holdBoard= [&](MonoLensDistortionCalibrator& calibrator, const BoardPose& pose)
	{
		const cv::Mat frame= drawBoard(pose);
		for (int frameIndex= 0; frameIndex < 3; ++frameIndex)
			feedFrame(calibrator, frame);
	};
	const auto solve= [](MonoLensDistortionCalibrator& calibrator)
	{
		calibrator.computeCameraCalibration();
		for (int waitCount= 0; waitCount < 6000 && !calibrator.getIsCameraCalibrationComplete(); ++waitCount)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return calibrator.getIsCameraCalibrationComplete();
	};

	MonoLensDistortionCalibrator calibrator(frameWidth, frameHeight, pattern, sampleCount);

	// A board that moves between frames is seen and not captured
	feedFrame(calibrator, drawBoard(flatPoses[0]));
	feedFrame(calibrator, drawBoard({cv::Vec3d(0.0, 0.0, 0.0), cv::Vec3d(-135.0, -60.0, boardDistanceMM)}));
	feedFrame(calibrator, drawBoard({cv::Vec3d(0.0, 0.0, 0.0), cv::Vec3d(-120.0, -60.0, boardDistanceMM)}));
	check(calibrator.areCurrentImagePointsValid() && calibrator.getCapturedSampleCount() == 0
			  && calibrator.getStabilityFraction() > 0.f && calibrator.getStabilityFraction() < 1.f,
		  "a board that moves between frames is seen and not captured");

	// Held still, it is captured once a detection a baseline old agrees with it
	const cv::Mat firstFrame= drawBoard(flatPoses[0]);
	feedFrame(calibrator, firstFrame);
	feedFrame(calibrator, firstFrame);
	const int countBeforeBaseline= calibrator.getCapturedSampleCount();
	feedFrame(calibrator, firstFrame);
	check(countBeforeBaseline == 0 && calibrator.getCapturedSampleCount() == 1
			  && calibrator.getCapturedBoundingQuads().size() == 4,
		  "a board held still across the baseline is captured, with its outline");

	// The captured board has to move before it counts again
	holdBoard(calibrator, flatPoses[0]);
	check(calibrator.getCapturedSampleCount() == 1 && !calibrator.areCurrentImagePointsValid(),
		  "a captured board that has not moved is not captured again");

	// The same video frame passed again is read once
	const cv::Mat secondFrame= drawBoard(flatPoses[1]);
	feedFrame(calibrator, secondFrame);
	for (int repeatIndex= 0; repeatIndex < 4; ++repeatIndex)
		calibrator.update(frameSequence - 1, frameTime + repeatIndex * frameInterval, &secondFrame);
	check(calibrator.getCapturedSampleCount() == 1, "a frame sequence number passed again is ignored");

	// A jump ahead in frame time leaves nothing recent to compare against
	frameTime+= 1.0;
	feedFrame(calibrator, secondFrame);
	const int countAfterJump= calibrator.getCapturedSampleCount();
	feedFrame(calibrator, secondFrame);
	feedFrame(calibrator, secondFrame);
	check(countAfterJump == 1 && calibrator.getCapturedSampleCount() == 2,
		  "a jump ahead in frame time starts the comparison over");

	// A stream that restarts earlier in time is picked up from there
	frameTime-= 50.0;
	holdBoard(calibrator, flatPoses[2]);
	check(calibrator.getCapturedSampleCount() == 3, "a frame time that runs backwards starts the comparison over");

	// Flat boards fill their quota, and then only a tilted board is taken
	for (size_t poseIndex= 3; poseIndex < flatPoses.size(); ++poseIndex)
		holdBoard(calibrator, flatPoses[poseIndex]);
	const int flatQuota= sampleCount - MonoLensDistortionCalibrator::k_minTiltedSampleCount;
	const bool bFlatQuotaFilled=
		calibrator.getCapturedSampleCount() == flatQuota && calibrator.getTiltedSampleCount() == 0;
	holdBoard(calibrator, {cv::Vec3d(0.0, 0.0, 0.0), cv::Vec3d(0.0, 0.0, boardDistanceMM)});
	check(bFlatQuotaFilled && calibrator.getCapturedSampleCount() == flatQuota && calibrator.wantsTiltedSample(),
		  "once the flat quota is full a flat board is refused and a tilted one is asked for");
	holdBoard(calibrator, tiltedPoses[0]);
	check(calibrator.getCapturedSampleCount() == flatQuota + 1 && calibrator.getTiltedSampleCount() == 1
			  && !calibrator.wantsTiltedSample(),
		  "a tilted board is taken after the flat quota is full");
	for (size_t poseIndex= 1; poseIndex < tiltedPoses.size(); ++poseIndex)
		holdBoard(calibrator, tiltedPoses[poseIndex]);
	check(calibrator.hasSampledAllCalibrationPatterns() && calibrator.computeCalibrationProgress() == 1.f
			  && (int)calibrator.getCapturedBoundingQuads().size() == 4 * sampleCount,
		  "twelve captures complete the set");

	// The set solves to the lens the frames were drawn through
	MikanMonoIntrinsics solvedIntrinsics;
	check(solve(calibrator) && !calibrator.wantsReplacementSamples() && calibrator.getDroppedSampleCount() == 0
			  && calibrator.getCameraCalibration(&solvedIntrinsics)
			  && is_double_nearly_equal(solvedIntrinsics.distorted_camera_matrix.x0, trueFocal, 0.02 * trueFocal)
			  && calibrator.getReprojectionError() < 1.f,
		  "a full capture set solves to the focal length the frames were drawn with");

	// The capture set file holds the views the solve ran on
	const std::filesystem::path captureSetPath=
		std::filesystem::temp_directory_path() / "mikan_common_standalone" / "capture_set.json";
	bool bCaptureSetRead= false;
	if (calibrator.writeCaptureSet(captureSetPath))
	{
		std::ifstream captureSetFile(captureSetPath);
		const nlohmann::json captureSet= nlohmann::json::parse(captureSetFile, nullptr, false);
		bCaptureSetRead= captureSet.is_object() && captureSet.value("width", 0) == frameWidth
						 && captureSet.value("height", 0) == frameHeight && captureSet.value("solved", false)
						 && captureSet["views"].size() == (size_t)sampleCount && captureSet["droppedViews"].empty()
						 && captureSet["views"][0]["points"].size() == 70 && captureSet["boardPoints"].size() == 70;
	}
	check(bCaptureSetRead, "the capture set file holds the frame size, the board and each view the solve ran on");

	// A reset leaves a calibrator that captures again
	calibrator.resetCalibrationState();
	const bool bResetEmpty= calibrator.getCapturedSampleCount() == 0 && !calibrator.getIsCameraCalibrationComplete()
							&& calibrator.getCapturedBoundingQuads().empty();
	holdBoard(calibrator, flatPoses[4]);
	check(bResetEmpty && calibrator.getCapturedSampleCount() == 1,
		  "a reset after a solve clears the set and the calibrator captures again");

	// A view whose corners do not fit the rest is dropped, and its replacement
	// completes the set. The view is a board bent as no lens would bend it.
	MonoLensDistortionCalibrator outlierCalibrator(frameWidth, frameHeight, pattern, sampleCount);
	holdBoard(outlierCalibrator, flatPoses[0]);
	{
		const cv::Mat straightFrame= drawBoard(flatPoses[1]);
		cv::Mat bendX(straightFrame.size(), CV_32FC1);
		cv::Mat bendY(straightFrame.size(), CV_32FC1);
		for (int y= 0; y < straightFrame.rows; ++y)
		{
			for (int x= 0; x < straightFrame.cols; ++x)
			{
				bendX.at<float>(y, x)= (float)x + 6.f * sinf((float)y / 40.f);
				bendY.at<float>(y, x)= (float)y + 6.f * sinf((float)x / 40.f);
			}
		}
		cv::Mat bentFrame;
		cv::remap(straightFrame, bentFrame, bendX, bendY, cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(255));
		for (int frameIndex= 0; frameIndex < 3; ++frameIndex)
			feedFrame(outlierCalibrator, bentFrame);
	}
	for (size_t poseIndex= 2; poseIndex < flatPoses.size(); ++poseIndex)
		holdBoard(outlierCalibrator, flatPoses[poseIndex]);
	for (const BoardPose& pose : tiltedPoses)
		holdBoard(outlierCalibrator, pose);
	const bool bOutlierSetFull= outlierCalibrator.hasSampledAllCalibrationPatterns();
	check(bOutlierSetFull && solve(outlierCalibrator) && outlierCalibrator.wantsReplacementSamples()
			  && outlierCalibrator.getDroppedSampleCount() == 1
			  && outlierCalibrator.getCapturedSampleCount() == sampleCount - 1
			  && !outlierCalibrator.getCameraCalibration(&solvedIntrinsics),
		  "a view that does not fit the rest is dropped and the calibrator asks for a replacement");
	outlierCalibrator.resumeCapture();
	holdBoard(outlierCalibrator, flatPoses[1]);
	check(outlierCalibrator.hasSampledAllCalibrationPatterns() && solve(outlierCalibrator)
			  && !outlierCalibrator.wantsReplacementSamples()
			  && outlierCalibrator.getCameraCalibration(&solvedIntrinsics)
			  && is_double_nearly_equal(solvedIntrinsics.distorted_camera_matrix.x0, trueFocal, 0.02 * trueFocal),
		  "a replacement for the dropped view completes the set and it solves");
}
} // namespace

int main(int argc, char** argv)
{
	bool bListDevices= false;
	for (int argIndex= 1; argIndex < argc; ++argIndex)
	{
		if (strcmp(argv[argIndex], "--devices") == 0)
			bListDevices= true;
	}

	LoggerSettings loggerSettings= {};
	loggerSettings.min_log_level= LogSeverityLevel::info;
	loggerSettings.enable_console= true;
	log_init(loggerSettings);

	checkUsbDeviceIds();
	checkHashUtils();
	checkThreadUtils();
	checkPathUtils();
	checkStringUtils();
	checkOSUtils();
	checkMath();
	checkProfiler();
	checkFrameTimer();
	checkAutomationProtocol();
	checkAutomationSocket();
	checkOpenCVGlue();
	checkCameraMath();
	checkPatternFinders();
	checkLensCalibrator();
	checkCudaDriverUtils();
#if defined(MIKAN_COMMON_STANDALONE_ONNX)
	checkOnnxProviders();
#endif
	if (bListDevices)
		listDevices();

	log_dispose();

	printf(g_failureCount == 0 ? "MikanCommon standalone checks passed\n" : "MikanCommon standalone checks FAILED\n");
	return g_failureCount == 0 ? 0 : 1;
}
