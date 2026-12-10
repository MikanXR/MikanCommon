#include "AVFDeviceInfo.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <numeric>
#include <sstream>

int AVFDeviceInfo::findFormatByName(const std::string& modeName) const
{
	for (size_t formatIndex= 0; formatIndex < formats.size(); ++formatIndex)
	{
		if (formats[formatIndex].modeName == modeName)
		{
			return (int)formatIndex;
		}
	}

	return -1;
}

namespace AVFFormatUtils
{
uint32_t getDeliveredPixelFormat(uint32_t nativePixelFormat)
{
	switch (nativePixelFormat)
	{
	case k_pixelFormatYUY2:
	case k_pixelFormatNV12FullRange:
		return nativePixelFormat;
	default:
		return k_pixelFormatNV12VideoRange;
	}
}

const char* getSupportedFormatName(uint32_t deliveredPixelFormat)
{
	switch (deliveredPixelFormat)
	{
	case k_pixelFormatYUY2:
		return "YUY2";
	case k_pixelFormatNV12VideoRange:
	case k_pixelFormatNV12FullRange:
		return "NV12";
	default:
		return nullptr;
	}
}

void makeFrameRate(int64_t frameDurationValue, int32_t frameDurationTimescale, int& outNumerator, int& outDenominator)
{
	outNumerator= 0;
	outDenominator= 0;
	if (frameDurationValue <= 0 || frameDurationTimescale <= 0)
		return;

	const double fps= static_cast<double>(frameDurationTimescale) / static_cast<double>(frameDurationValue);

	// Whole rates, half rates such as 7.5, and the NTSC rates
	static const int k_denominators[]= {1, 2, 1001};
	for (const int denominator : k_denominators)
	{
		const double numerator= std::round(fps * denominator);
		if (numerator >= 1.0 && std::abs(numerator / denominator - fps) < 0.005)
		{
			outNumerator= static_cast<int>(numerator);
			outDenominator= denominator;
			return;
		}
	}

	const int64_t divisor= std::gcd(static_cast<int64_t>(frameDurationTimescale), frameDurationValue);
	outNumerator= static_cast<int>(frameDurationTimescale / divisor);
	outDenominator= static_cast<int>(frameDurationValue / divisor);
}

std::string makeVideoModeName(int width, int height, int frameRateNumerator, int frameRateDenominator,
							  const std::string& formatName)
{
	std::ostringstream ss;

	ss << width << "x" << height;

	if (frameRateDenominator != 0)
	{
		const double fps= static_cast<double>(frameRateNumerator) / frameRateDenominator;

		ss << "@" << std::fixed << std::setprecision(0) << fps << "fps";
	}

	if (!formatName.empty())
	{
		ss << " (" << formatName << ")";
	}

	return ss.str();
}

bool parseUsbLocation(const std::string& uniqueId, AVFUsbLocation& outLocation)
{
	// "0x", at least one digit of location, four of vendor and four of product
	const size_t k_prefixLength= 2;
	const size_t k_idDigitCount= 8;
	const size_t k_maxLocationDigitCount= 8;

	if (uniqueId.size() <= k_prefixLength + k_idDigitCount || uniqueId.compare(0, k_prefixLength, "0x") != 0)
		return false;

	const std::string digits= uniqueId.substr(k_prefixLength);
	if (digits.size() > k_maxLocationDigitCount + k_idDigitCount)
		return false;

	for (const char digit : digits)
	{
		if (!std::isxdigit(static_cast<unsigned char>(digit)))
			return false;
	}

	const size_t locationDigitCount= digits.size() - k_idDigitCount;

	outLocation.locationId= (uint32_t)std::stoul(digits.substr(0, locationDigitCount), nullptr, 16);
	outLocation.vendorId= (uint16_t)std::stoul(digits.substr(locationDigitCount, 4), nullptr, 16);
	outLocation.productId= (uint16_t)std::stoul(digits.substr(locationDigitCount + 4, 4), nullptr, 16);

	return true;
}

std::string makeUsbDevicePath(uint16_t vendorId, uint16_t productId, const std::string& serialNumber)
{
	char ids[16];
	snprintf(ids, sizeof(ids), "%04x:%04x", vendorId, productId);

	return std::string("usb:") + ids + ":" + serialNumber;
}

std::string makeUniqueIdDevicePath(const std::string& uniqueId) { return "avf:" + uniqueId; }
} // namespace AVFFormatUtils
