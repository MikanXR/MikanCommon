#pragma once

#include "AVFDeviceInfo.h"
#include "IVideoDevice.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace UvcControlUtils
{
/// The two units of a camera's video control interface that carry its settings
enum class eUvcUnit
{
	cameraTerminal,
	processingUnit
};

/// One value inside a UVC control. Most controls hold a single value. Pan and
/// tilt share one control, as do the red and blue balance, each at its own offset.
struct UvcControlField
{
	eUvcUnit unit= eUvcUnit::cameraTerminal;
	uint8_t selector= 0;
	uint8_t controlLength= 0; // Bytes in the whole control
	uint8_t fieldOffset= 0;   // Where this value starts inside it
	uint8_t fieldLength= 0;   // Bytes in this value
	bool bSigned= false;
};

/// A setting, and the control that hands it over to the camera's own
/// adjustment. Writing the setting only takes effect while that is switched to manual.
struct UvcSettingControl
{
	UvcControlField value;
	bool bHasAutomaticControl= false;
	UvcControlField automatic;
	int manualValue= 0; // The automatic control's value that means "manual"
};

/// The UVC control behind a setting. False for a setting UVC has no control for.
bool getSettingControl(const eVideoSettingType settingType, UvcSettingControl& outControl);

/// Reads a field's little endian value out of a control's bytes
int unpackField(const uint8_t* controlData, const UvcControlField& field);
/// Writes a field's value into a control's bytes, leaving the other bytes as they are
void packField(uint8_t* controlData, const UvcControlField& field, int value);

/// The video control interface of a camera and the ids of its two setting units
struct UvcInterfaceInfo
{
	int videoControlInterface= -1;
	int cameraTerminalId= -1;
	int processingUnitId= -1;
};

/// Finds the video control interface and its units in a USB configuration
/// descriptor. False when the device has no video control interface.
bool parseVideoControlInterface(const uint8_t* configDescriptor, size_t byteCount, UvcInterfaceInfo& outInfo);
} // namespace UvcControlUtils

/// The settings of a UVC camera, read and written as control requests to the
/// camera's default endpoint. The requests go beside the system's own camera
/// driver, which keeps the video interfaces, so capture runs on undisturbed.
///
/// Ranges and values are read once in open() and kept, so the reads cost no USB
/// transfer. A value the camera changes by itself while a setting is automatic
/// is not followed.
class UvcCameraControl
{
public:
	UvcCameraControl()= default;
	~UvcCameraControl();

	UvcCameraControl(const UvcCameraControl&)= delete;
	UvcCameraControl& operator=(const UvcCameraControl&)= delete;

	/// The serial number string of the USB device at a location. False when no
	/// device is there or it has no serial number.
	static bool findSerialNumber(const AVFUsbLocation& usbLocation, std::string& outSerialNumber);

	bool open(const AVFUsbLocation& usbLocation);
	void close();
	bool getIsOpen() const { return m_deviceInterface != nullptr; }

	/// Turns auto exposure priority off where the camera has the control, so a
	/// camera in dim light raises its gain and holds its frame rate
	void disableAutoExposurePriority();

	bool getConstraint(const eVideoSettingType settingType, VideoSettingConstraint& outConstraint) const;
	int getValue(const eVideoSettingType settingType) const;
	bool setValue(const eVideoSettingType settingType, int value);

private:
	struct CachedSetting
	{
		bool bSupported= false;
		VideoSettingConstraint constraint;
		int value= 0;
	};

	bool sendRequest(bool bWrite, uint8_t request, const UvcControlUtils::UvcControlField& field,
					 uint8_t* controlData) const;
	bool readField(uint8_t request, const UvcControlUtils::UvcControlField& field, int& outValue) const;
	bool writeField(const UvcControlUtils::UvcControlField& field, int value) const;
	void readSetting(const eVideoSettingType settingType);

	// An IOUSBDeviceInterface**, held untyped to keep IOKit out of this header
	void* m_deviceInterface= nullptr;
	UvcControlUtils::UvcInterfaceInfo m_interfaceInfo;
	std::array<CachedSetting, (size_t)eVideoSettingType::COUNT> m_settings;
};
