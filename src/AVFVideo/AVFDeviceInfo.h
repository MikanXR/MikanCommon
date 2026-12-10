#pragma once

#include "IUsbVideoDevice.h"

#include <cstdint>
#include <string>
#include <vector>

/// One video mode of a capture device: a pixel format at a size and a frame rate
struct AVFDeviceFormatInfo
{
	size_t nativeFormatIndex= 0;      // Index into the capture device's own format list
	uint32_t deliveredPixelFormat= 0; // The CoreVideo pixel format frames are asked for in
	std::string formatName;           // The format name the editor shows and matches ("YUY2", "NV12")
	int width= 0;
	int height= 0;
	// The frame rate in the terms the editor shows and compares: 30/1, 15/2, 30000/1001
	int frameRateNumerator= 0;
	int frameRateDenominator= 0;
	// The frame duration as the camera's format lists it, which is the only form
	// AVFoundation accepts back
	int64_t frameDurationValue= 0;
	int32_t frameDurationTimescale= 0;
	std::string modeName; // "<w>x<h>@<fps>fps (<format>)"
	VideoColorimetry colorimetry= {eVideoColorMatrix::BT601, eVideoTransferFunction::SRGB, false};
};

/// Where a camera sits on the USB bus, read out of the id AVFoundation gives it
struct AVFUsbLocation
{
	uint32_t locationId= 0;
	uint16_t vendorId= 0;
	uint16_t productId= 0;
};

/// One capture device as found by enumeration
struct AVFDeviceInfo
{
	std::string devicePath;   // "usb:<vendor>:<product>:<serial>", or "avf:<unique id>" where there is no serial
	std::string uniqueId;     // AVFoundation's id for the device right now, which names its USB port
	std::string friendlyName; // The localized device name
	bool bIsUsbDevice= false;
	AVFUsbLocation usbLocation;
	std::vector<AVFDeviceFormatInfo> formats;

	int findFormatByName(const std::string& modeName) const;
};

namespace AVFFormatUtils
{
/// The CoreVideo pixel formats this backend delivers. Their values are the four
/// character codes CoreVideo defines, repeated here so the camera-free code needs no framework.
inline constexpr uint32_t k_pixelFormatYUY2= 0x79757673;           // 'yuvs'
inline constexpr uint32_t k_pixelFormatNV12VideoRange= 0x34323076; // '420v'
inline constexpr uint32_t k_pixelFormatNV12FullRange= 0x34323066;  // '420f'

/// The pixel format a native camera format is delivered in. A camera's packed
/// 4:2:2 passes through, and everything else is asked for as NV12, which
/// AVFoundation converts or decodes to.
uint32_t getDeliveredPixelFormat(uint32_t nativePixelFormat);

/// The editor's name for a delivered pixel format, or nullptr for one this backend does not deliver
const char* getSupportedFormatName(uint32_t deliveredPixelFormat);

/// The mode name the editor parses and persists: "1280x720@30fps (NV12)"
std::string makeVideoModeName(int width, int height, int frameRateNumerator, int frameRateDenominator,
							  const std::string& formatName);

/// The frame rate of a frame duration as a small fraction. A camera lists a duration in
/// units such as a ten millionth of a second, so 30 fps arrives as 10000000 over 333333.
/// The editor shows a rate over 1 as a whole number and matches rates by their two terms.
void makeFrameRate(int64_t frameDurationValue, int32_t frameDurationTimescale, int& outNumerator, int& outDenominator);

/// Reads the USB location, vendor and product out of the id AVFoundation gives
/// a USB camera: "0x" then the location in hex, then four hex digits each of
/// vendor and product. False for any other id, such as the built-in camera's UUID.
bool parseUsbLocation(const std::string& uniqueId, AVFUsbLocation& outLocation);

/// The device path of a USB camera with a serial number. It names the camera
/// and not its port, so it holds across a replug into another port.
std::string makeUsbDevicePath(uint16_t vendorId, uint16_t productId, const std::string& serialNumber);

/// The device path of a camera with no USB serial number
std::string makeUniqueIdDevicePath(const std::string& uniqueId);
} // namespace AVFFormatUtils
