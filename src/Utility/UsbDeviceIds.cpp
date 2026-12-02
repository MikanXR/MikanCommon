#include "UsbDeviceIds.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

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
} // namespace

bool parseUsbDeviceIds(const std::string& devicePath, unsigned int& outVendorId, unsigned int& outProductId)
{
	std::string lowerPath= devicePath;
	std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(),
				   [](unsigned char c) { return (char)std::tolower(c); });

	const size_t idsStart= lowerPath.find("usb#vid_");
	if (idsStart == std::string::npos)
		return false;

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
