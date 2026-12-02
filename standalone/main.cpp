// The standalone build's entry point. Compiling and linking every set is the
// main thing this executable proves. The checks below cover behavior that
// needs no hardware, and --devices adds a pass over the cameras the
// platform's capture backend enumerates on this machine.

#include "IUsbVideoDevice.h"
#include "Logger.h"
#include "OSUtils.h"
#include "PathUtils.h"
#include "StringUtils.h"
#include "UsbDeviceIds.h"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>
#include <string>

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
	if (bListDevices)
		listDevices();

	log_dispose();

	printf(g_failureCount == 0 ? "MikanCommon standalone checks passed\n" : "MikanCommon standalone checks FAILED\n");
	return g_failureCount == 0 ? 0 : 1;
}
