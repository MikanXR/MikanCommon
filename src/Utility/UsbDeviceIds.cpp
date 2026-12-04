#include "UsbDeviceIds.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#if defined(__linux__)
#include <filesystem>
#include <fstream>
#endif

namespace
{
// Reads the hex number that follows a marker, e.g. the 046d of "vid_046d"
bool parseHexAfter(const std::string& text, size_t searchStart, const char* marker, unsigned int& outValue,
				   size_t& outEnd)
{
	const size_t markerStart= text.find(marker, searchStart);
	if (markerStart == std::string::npos)
		return false;

	const char* digits= text.c_str() + markerStart + std::string(marker).size();
	char* digitsEnd= nullptr;
	const unsigned long value= std::strtoul(digits, &digitsEnd, 16);
	if (digitsEnd == digits)
		return false;

	outValue= (unsigned int)value;
	outEnd= (size_t)(digitsEnd - text.c_str());
	return true;
}

#if defined(__linux__)
// Reads a sysfs attribute file that holds one hex number, as idVendor does
bool readHexAttribute(const std::filesystem::path& attributePath, unsigned int& outValue)
{
	std::ifstream attributeFile(attributePath);
	std::string text;
	if (!(attributeFile >> text))
		return false;

	char* digitsEnd= nullptr;
	const unsigned long value= std::strtoul(text.c_str(), &digitsEnd, 16);
	if (digitsEnd == text.c_str() || *digitsEnd != '\0')
		return false;

	outValue= (unsigned int)value;
	return true;
}

// A video node's path carries no ids. sysfs lists the node under its class,
// with a link to the USB interface that owns it, and the USB device above
// that interface holds the ids.
bool readVideoNodeUsbDeviceIds(const std::string& devicePath, unsigned int& outVendorId, unsigned int& outProductId)
{
	if (devicePath.empty() || devicePath[0] != '/')
		return false;

	// A stable name under /dev/v4l/by-id is a link to the node
	std::error_code errorCode;
	const std::filesystem::path nodePath= std::filesystem::canonical(devicePath, errorCode);
	if (errorCode)
		return false;

	std::filesystem::path sysfsPath= std::filesystem::canonical(
		std::filesystem::path("/sys/class/video4linux") / nodePath.filename() / "device", errorCode);
	if (errorCode)
		return false;

	// The interface first, then the device it belongs to
	for (int level= 0; level < 2; ++level)
	{
		unsigned int vendorId= 0;
		unsigned int productId= 0;
		if (readHexAttribute(sysfsPath / "idVendor", vendorId) && readHexAttribute(sysfsPath / "idProduct", productId))
		{
			outVendorId= vendorId;
			outProductId= productId;
			return true;
		}

		sysfsPath= sysfsPath.parent_path();
	}

	return false;
}
#endif // __linux__
} // namespace

bool parseUsbDeviceIds(const std::string& devicePath, unsigned int& outVendorId, unsigned int& outProductId)
{
	std::string lowerPath= devicePath;
	std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(),
				   [](unsigned char c) { return (char)std::tolower(c); });

	const size_t idsStart= lowerPath.find("usb#vid_");
	if (idsStart == std::string::npos)
	{
#if defined(__linux__)
		return readVideoNodeUsbDeviceIds(devicePath, outVendorId, outProductId);
#else
		return false;
#endif
	}

	unsigned int vendorId= 0;
	unsigned int productId= 0;
	size_t vendorEnd= 0;
	size_t productEnd= 0;
	if (!parseHexAfter(lowerPath, idsStart, "vid_", vendorId, vendorEnd))
		return false;
	// The product id follows the vendor id directly, as "&pid_"
	if (lowerPath.compare(vendorEnd, 5, "&pid_") != 0
		|| !parseHexAfter(lowerPath, vendorEnd, "pid_", productId, productEnd))
		return false;

	outVendorId= vendorId;
	outProductId= productId;
	return true;
}
