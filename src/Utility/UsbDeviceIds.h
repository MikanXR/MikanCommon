#pragma once

#include "MikanUtilityExport.h"

#include <string>

// Reads the USB vendor and product ids of a capture device from its device
// path. A Windows symbolic link carries them as "usb#vid_046d&pid_082d". A
// Linux video node, by its /dev/video name or its stable name under
// /dev/v4l/by-id, carries none, so they are looked up in sysfs, which makes
// the call a few small file reads there. False for a device that is not USB.
MIKAN_UTILITY_FUNC(bool)
parseUsbDeviceIds(const std::string& devicePath, unsigned int& outVendorId, unsigned int& outProductId);
