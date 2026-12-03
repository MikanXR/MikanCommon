// The standalone build's entry point. Compiling and linking every set is the
// main thing this executable proves. The checks below cover behavior that
// needs no hardware, and --devices adds a pass over the cameras the
// platform's capture backend enumerates on this machine.

#include "AutomationProtocol.h"
#include "AutomationSocket.h"
#include "FrameTimer.h"
#include "IUsbVideoDevice.h"
#include "Logger.h"
#include "LoopbackClient.h"
#include "MathGLM.h"
#include "MathUtility.h"
#include "MikanProfiler.h"
#include "OSUtils.h"
#include "PathUtils.h"
#include "StringUtils.h"
#include "Transform.h"
#include "UsbDeviceIds.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include "MikanWMFVideoDeviceManager.h"

#include <windows.h>

#include <mfapi.h>

using PlatformVideoDeviceManager= MikanWMFVideoDeviceManager;
#else
#include "MikanV4L2VideoDeviceManager.h"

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
	checkPathUtils();
	checkStringUtils();
	checkOSUtils();
	checkMath();
	checkProfiler();
	checkFrameTimer();
	checkAutomationProtocol();
	checkAutomationSocket();
	if (bListDevices)
		listDevices();

	log_dispose();

	printf(g_failureCount == 0 ? "MikanCommon standalone checks passed\n" : "MikanCommon standalone checks FAILED\n");
	return g_failureCount == 0 ? 0 : 1;
}
