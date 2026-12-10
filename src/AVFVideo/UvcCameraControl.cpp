#include "UvcCameraControl.h"

#include "Logger.h"

#include <cstring>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>

namespace
{
// Values the USB Video Class specification fixes
namespace Uvc
{
const uint8_t k_videoInterfaceClass= 0x0E;
const uint8_t k_videoControlSubclass= 0x01;
const uint8_t k_interfaceDescriptorType= 0x04;
const uint8_t k_classInterfaceDescriptorType= 0x24;
const uint8_t k_inputTerminalSubtype= 0x02;
const uint8_t k_processingUnitSubtype= 0x05;
const uint16_t k_cameraTerminalType= 0x0201;

const uint8_t k_setCur= 0x01;
const uint8_t k_getCur= 0x81;
const uint8_t k_getMin= 0x82;
const uint8_t k_getMax= 0x83;
const uint8_t k_getRes= 0x84;
const uint8_t k_getDef= 0x87;

// Class requests to an interface, device to host and host to device
const uint8_t k_requestTypeRead= 0xA1;
const uint8_t k_requestTypeWrite= 0x21;

// Camera terminal control selectors
const uint8_t k_ctAutoExposureMode= 0x02;
const uint8_t k_ctAutoExposurePriority= 0x03;
const uint8_t k_ctExposureTimeAbsolute= 0x04;
const uint8_t k_ctFocusAbsolute= 0x06;
const uint8_t k_ctFocusAuto= 0x08;
const uint8_t k_ctIrisAbsolute= 0x09;
const uint8_t k_ctZoomAbsolute= 0x0B;
const uint8_t k_ctPanTiltAbsolute= 0x0D;
const uint8_t k_ctRollAbsolute= 0x0F;

// Processing unit control selectors
const uint8_t k_puBrightness= 0x02;
const uint8_t k_puContrast= 0x03;
const uint8_t k_puGain= 0x04;
const uint8_t k_puHue= 0x06;
const uint8_t k_puSaturation= 0x07;
const uint8_t k_puSharpness= 0x08;
const uint8_t k_puGamma= 0x09;
const uint8_t k_puWhiteBalanceTemperature= 0x0A;
const uint8_t k_puWhiteBalanceTemperatureAuto= 0x0B;
const uint8_t k_puWhiteBalanceComponent= 0x0C;
const uint8_t k_puWhiteBalanceComponentAuto= 0x0D;
const uint8_t k_puHueAuto= 0x10;

// The auto exposure mode bit that means the exposure time is set by the host
const int k_autoExposureModeManual= 1;
} // namespace Uvc

const size_t k_maxControlLength= 8;
// A camera that does not answer a control request is given up on after this long
const uint32_t k_requestTimeoutMs= 500;

using UvcControlUtils::eUvcUnit;
using UvcControlUtils::UvcControlField;

constexpr UvcControlField makeField(eUvcUnit unit, uint8_t selector, uint8_t length, bool bSigned)
{
	return {unit, selector, length, 0, length, bSigned};
}

IOUSBDeviceInterface182** asDeviceInterface(void* deviceInterface)
{
	return static_cast<IOUSBDeviceInterface182**>(deviceInterface);
}

bool readNumberProperty(io_service_t service, CFStringRef key, uint32_t& outValue)
{
	bool bSuccess= false;

	CFTypeRef property= IORegistryEntryCreateCFProperty(service, key, kCFAllocatorDefault, 0);
	if (property != nullptr)
	{
		if (CFGetTypeID(property) == CFNumberGetTypeID())
		{
			SInt64 value= 0;
			bSuccess= CFNumberGetValue(static_cast<CFNumberRef>(property), kCFNumberSInt64Type, &value);
			outValue= (uint32_t)value;
		}
		CFRelease(property);
	}

	return bSuccess;
}

// The USB device at a location, checked against the vendor and product the
// caller expects there. The caller releases the service.
io_service_t findUsbDeviceService(const AVFUsbLocation& usbLocation)
{
	io_iterator_t iterator= IO_OBJECT_NULL;
	if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOUSBHostDevice"), &iterator)
		!= KERN_SUCCESS)
	{
		return IO_OBJECT_NULL;
	}

	io_service_t foundService= IO_OBJECT_NULL;
	for (io_service_t service= IOIteratorNext(iterator); service != IO_OBJECT_NULL; service= IOIteratorNext(iterator))
	{
		uint32_t locationId= 0;
		uint32_t vendorId= 0;
		uint32_t productId= 0;
		if (foundService == IO_OBJECT_NULL && readNumberProperty(service, CFSTR("locationID"), locationId)
			&& readNumberProperty(service, CFSTR("idVendor"), vendorId)
			&& readNumberProperty(service, CFSTR("idProduct"), productId) && locationId == usbLocation.locationId
			&& vendorId == usbLocation.vendorId && productId == usbLocation.productId)
		{
			foundService= service;
		}
		else
		{
			IOObjectRelease(service);
		}
	}
	IOObjectRelease(iterator);

	return foundService;
}
} // namespace

namespace UvcControlUtils
{
bool getSettingControl(const eVideoSettingType settingType, UvcSettingControl& outControl)
{
	const eUvcUnit terminal= eUvcUnit::cameraTerminal;
	const eUvcUnit processing= eUvcUnit::processingUnit;
	const UvcControlField noAutomatic= {};

	switch (settingType)
	{
	case eVideoSettingType::Brightness:
		outControl= {makeField(processing, Uvc::k_puBrightness, 2, true), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Contrast:
		outControl= {makeField(processing, Uvc::k_puContrast, 2, false), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Hue:
		outControl= {makeField(processing, Uvc::k_puHue, 2, true), true,
					 makeField(processing, Uvc::k_puHueAuto, 1, false), 0};
		return true;
	case eVideoSettingType::Saturation:
		outControl= {makeField(processing, Uvc::k_puSaturation, 2, false), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Sharpness:
		outControl= {makeField(processing, Uvc::k_puSharpness, 2, false), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Gamma:
		outControl= {makeField(processing, Uvc::k_puGamma, 2, false), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::WhiteBalance:
		outControl= {makeField(processing, Uvc::k_puWhiteBalanceTemperature, 2, false), true,
					 makeField(processing, Uvc::k_puWhiteBalanceTemperatureAuto, 1, false), 0};
		return true;
	// The component control holds blue then red, two bytes each
	case eVideoSettingType::BlueBalance:
		outControl= {{processing, Uvc::k_puWhiteBalanceComponent, 4, 0, 2, false},
					 true,
					 makeField(processing, Uvc::k_puWhiteBalanceComponentAuto, 1, false),
					 0};
		return true;
	case eVideoSettingType::RedBalance:
		outControl= {{processing, Uvc::k_puWhiteBalanceComponent, 4, 2, 2, false},
					 true,
					 makeField(processing, Uvc::k_puWhiteBalanceComponentAuto, 1, false),
					 0};
		return true;
	case eVideoSettingType::Gain:
		outControl= {makeField(processing, Uvc::k_puGain, 2, false), false, noAutomatic, 0};
		return true;
	// The pan and tilt control holds pan then tilt, four bytes each
	case eVideoSettingType::Pan:
		outControl= {{terminal, Uvc::k_ctPanTiltAbsolute, 8, 0, 4, true}, false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Tilt:
		outControl= {{terminal, Uvc::k_ctPanTiltAbsolute, 8, 4, 4, true}, false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Roll:
		outControl= {makeField(terminal, Uvc::k_ctRollAbsolute, 2, true), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Zoom:
		outControl= {makeField(terminal, Uvc::k_ctZoomAbsolute, 2, false), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Exposure:
		outControl= {makeField(terminal, Uvc::k_ctExposureTimeAbsolute, 4, false), true,
					 makeField(terminal, Uvc::k_ctAutoExposureMode, 1, false), Uvc::k_autoExposureModeManual};
		return true;
	case eVideoSettingType::Iris:
		outControl= {makeField(terminal, Uvc::k_ctIrisAbsolute, 2, false), false, noAutomatic, 0};
		return true;
	case eVideoSettingType::Focus:
		outControl= {makeField(terminal, Uvc::k_ctFocusAbsolute, 2, false), true,
					 makeField(terminal, Uvc::k_ctFocusAuto, 1, false), 0};
		return true;
	// UVC has no green balance
	default:
		return false;
	}
}

int unpackField(const uint8_t* controlData, const UvcControlField& field)
{
	uint32_t rawValue= 0;
	for (int byteIndex= field.fieldLength - 1; byteIndex >= 0; --byteIndex)
	{
		rawValue= (rawValue << 8) | controlData[field.fieldOffset + byteIndex];
	}

	// Sign extend a field narrower than an int
	if (field.bSigned && field.fieldLength < 4)
	{
		const uint32_t signBit= 1u << (field.fieldLength * 8 - 1);
		if ((rawValue & signBit) != 0)
		{
			rawValue|= ~((signBit << 1) - 1);
		}
	}

	return (int)rawValue;
}

void packField(uint8_t* controlData, const UvcControlField& field, int value)
{
	const uint32_t rawValue= (uint32_t)value;
	for (int byteIndex= 0; byteIndex < field.fieldLength; ++byteIndex)
	{
		controlData[field.fieldOffset + byteIndex]= (uint8_t)(rawValue >> (8 * byteIndex));
	}
}

bool parseVideoControlInterface(const uint8_t* configDescriptor, size_t byteCount, UvcInterfaceInfo& outInfo)
{
	outInfo= UvcInterfaceInfo();

	// Every descriptor starts with its own length and its type
	bool bInVideoControlInterface= false;
	for (size_t offset= 0; offset + 2 <= byteCount;)
	{
		const uint8_t* descriptor= configDescriptor + offset;
		const uint8_t descriptorLength= descriptor[0];
		const uint8_t descriptorType= descriptor[1];
		if (descriptorLength < 2 || offset + descriptorLength > byteCount)
			break;

		if (descriptorType == Uvc::k_interfaceDescriptorType && descriptorLength >= 9)
		{
			bInVideoControlInterface=
				descriptor[5] == Uvc::k_videoInterfaceClass && descriptor[6] == Uvc::k_videoControlSubclass;
			if (bInVideoControlInterface && outInfo.videoControlInterface < 0)
			{
				outInfo.videoControlInterface= descriptor[2];
			}
		}
		else if (descriptorType == Uvc::k_classInterfaceDescriptorType && bInVideoControlInterface
				 && descriptorLength >= 4)
		{
			const uint8_t subtype= descriptor[2];
			if (subtype == Uvc::k_inputTerminalSubtype && descriptorLength >= 8 && outInfo.cameraTerminalId < 0
				&& (descriptor[4] | (descriptor[5] << 8)) == Uvc::k_cameraTerminalType)
			{
				outInfo.cameraTerminalId= descriptor[3];
			}
			else if (subtype == Uvc::k_processingUnitSubtype && outInfo.processingUnitId < 0)
			{
				outInfo.processingUnitId= descriptor[3];
			}
		}

		offset+= descriptorLength;
	}

	return outInfo.videoControlInterface >= 0;
}
} // namespace UvcControlUtils

UvcCameraControl::~UvcCameraControl() { close(); }

bool UvcCameraControl::findSerialNumber(const AVFUsbLocation& usbLocation, std::string& outSerialNumber)
{
	const io_service_t service= findUsbDeviceService(usbLocation);
	if (service == IO_OBJECT_NULL)
		return false;

	bool bSuccess= false;

	CFTypeRef property= IORegistryEntryCreateCFProperty(service, CFSTR("USB Serial Number"), kCFAllocatorDefault, 0);
	if (property != nullptr)
	{
		char serialNumber[256];
		if (CFGetTypeID(property) == CFStringGetTypeID()
			&& CFStringGetCString(static_cast<CFStringRef>(property), serialNumber, sizeof(serialNumber),
								  kCFStringEncodingUTF8)
			&& serialNumber[0] != '\0')
		{
			outSerialNumber= serialNumber;
			bSuccess= true;
		}
		CFRelease(property);
	}
	IOObjectRelease(service);

	return bSuccess;
}

bool UvcCameraControl::open(const AVFUsbLocation& usbLocation)
{
	close();

	const io_service_t service= findUsbDeviceService(usbLocation);
	if (service == IO_OBJECT_NULL)
		return false;

	IOCFPlugInInterface** plugIn= nullptr;
	SInt32 score= 0;
	const kern_return_t plugInResult= IOCreatePlugInInterfaceForService(service, kIOUSBDeviceUserClientTypeID,
																		kIOCFPlugInInterfaceID, &plugIn, &score);
	IOObjectRelease(service);
	if (plugInResult != KERN_SUCCESS || plugIn == nullptr)
	{
		MIKAN_LOG_WARNING("UvcCameraControl::open") << "No USB device interface, camera settings are unavailable";
		return false;
	}

	IOUSBDeviceInterface182** deviceInterface= nullptr;
	(*plugIn)->QueryInterface(plugIn, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID182),
							  reinterpret_cast<LPVOID*>(&deviceInterface));
	(*plugIn)->Release(plugIn);
	if (deviceInterface == nullptr)
		return false;

	// The device itself is not opened: a control request to the default endpoint
	// needs no exclusive access, and the system's camera driver keeps the interfaces
	IOUSBConfigurationDescriptorPtr configDescriptor= nullptr;
	if ((*deviceInterface)->GetConfigurationDescriptorPtr(deviceInterface, 0, &configDescriptor) != kIOReturnSuccess
		|| configDescriptor == nullptr
		|| !UvcControlUtils::parseVideoControlInterface(reinterpret_cast<const uint8_t*>(configDescriptor),
														USBToHostWord(configDescriptor->wTotalLength), m_interfaceInfo))
	{
		(*deviceInterface)->Release(deviceInterface);
		return false;
	}

	m_deviceInterface= deviceInterface;

	for (int settingIndex= 0; settingIndex < (int)eVideoSettingType::COUNT; ++settingIndex)
	{
		readSetting((eVideoSettingType)settingIndex);
	}

	return true;
}

void UvcCameraControl::close()
{
	if (m_deviceInterface != nullptr)
	{
		IOUSBDeviceInterface182** deviceInterface= asDeviceInterface(m_deviceInterface);
		(*deviceInterface)->Release(deviceInterface);
		m_deviceInterface= nullptr;
	}

	m_interfaceInfo= UvcControlUtils::UvcInterfaceInfo();
	m_settings= {};
}

void UvcCameraControl::disableAutoExposurePriority()
{
	const UvcControlField priorityField= makeField(eUvcUnit::cameraTerminal, Uvc::k_ctAutoExposurePriority, 1, false);

	int priority= 0;
	if (!getIsOpen() || !readField(Uvc::k_getCur, priorityField, priority))
	{
		MIKAN_LOG_INFO("UvcCameraControl") << "The camera has no auto exposure priority control";
	}
	else if (priority == 0)
	{
		MIKAN_LOG_INFO("UvcCameraControl") << "Auto exposure priority is already off";
	}
	else if (writeField(priorityField, 0))
	{
		MIKAN_LOG_INFO("UvcCameraControl") << "Turned auto exposure priority off";
	}
	else
	{
		MIKAN_LOG_WARNING("UvcCameraControl") << "The camera would not turn auto exposure priority off";
	}
}

bool UvcCameraControl::getConstraint(const eVideoSettingType settingType, VideoSettingConstraint& outConstraint) const
{
	const CachedSetting& setting= m_settings[(size_t)settingType];
	if (!setting.bSupported)
		return false;

	outConstraint= setting.constraint;

	return true;
}

int UvcCameraControl::getValue(const eVideoSettingType settingType) const
{
	const CachedSetting& setting= m_settings[(size_t)settingType];

	return setting.bSupported ? setting.value : 0;
}

bool UvcCameraControl::setValue(const eVideoSettingType settingType, int value)
{
	UvcControlUtils::UvcSettingControl settingControl= {};
	CachedSetting& setting= m_settings[(size_t)settingType];
	if (!getIsOpen() || !setting.bSupported || !UvcControlUtils::getSettingControl(settingType, settingControl))
		return false;

	// A camera ignores a written value while it is adjusting the setting itself
	if (settingControl.bHasAutomaticControl && writeField(settingControl.automatic, settingControl.manualValue))
	{
		setting.constraint.is_automatic= false;
	}

	if (!writeField(settingControl.value, value))
		return false;

	setting.value= value;

	return true;
}

bool UvcCameraControl::sendRequest(bool bWrite, uint8_t request, const UvcControlField& field,
								   uint8_t* controlData) const
{
	const int unitId=
		field.unit == eUvcUnit::cameraTerminal ? m_interfaceInfo.cameraTerminalId : m_interfaceInfo.processingUnitId;
	if (m_deviceInterface == nullptr || unitId < 0)
		return false;

	IOUSBDevRequestTO deviceRequest= {};
	deviceRequest.bmRequestType= bWrite ? Uvc::k_requestTypeWrite : Uvc::k_requestTypeRead;
	deviceRequest.bRequest= request;
	deviceRequest.wValue= (UInt16)(field.selector << 8);
	deviceRequest.wIndex= (UInt16)((unitId << 8) | m_interfaceInfo.videoControlInterface);
	deviceRequest.wLength= field.controlLength;
	deviceRequest.pData= controlData;
	deviceRequest.noDataTimeout= k_requestTimeoutMs;
	deviceRequest.completionTimeout= k_requestTimeoutMs;

	IOUSBDeviceInterface182** deviceInterface= asDeviceInterface(m_deviceInterface);

	// A camera answers a control it does not have with a stall, which is the
	// ordinary way a missing control is found
	return (*deviceInterface)->DeviceRequestTO(deviceInterface, &deviceRequest) == kIOReturnSuccess;
}

bool UvcCameraControl::readField(uint8_t request, const UvcControlField& field, int& outValue) const
{
	uint8_t controlData[k_maxControlLength]= {};
	if (!sendRequest(false, request, field, controlData))
		return false;

	outValue= UvcControlUtils::unpackField(controlData, field);

	return true;
}

bool UvcCameraControl::writeField(const UvcControlField& field, int value) const
{
	uint8_t controlData[k_maxControlLength]= {};

	// A value that shares its control with another is written over the current bytes
	if (field.fieldLength != field.controlLength && !sendRequest(false, Uvc::k_getCur, field, controlData))
		return false;

	UvcControlUtils::packField(controlData, field, value);

	return sendRequest(true, Uvc::k_setCur, field, controlData);
}

void UvcCameraControl::readSetting(const eVideoSettingType settingType)
{
	CachedSetting& setting= m_settings[(size_t)settingType];
	setting= CachedSetting();

	UvcControlUtils::UvcSettingControl settingControl= {};
	if (!UvcControlUtils::getSettingControl(settingType, settingControl))
		return;

	const UvcControlField& field= settingControl.value;
	if (!readField(Uvc::k_getMin, field, setting.constraint.min_value)
		|| !readField(Uvc::k_getMax, field, setting.constraint.max_value)
		|| !readField(Uvc::k_getCur, field, setting.value))
	{
		return;
	}

	// A camera may leave out the step and the default
	if (!readField(Uvc::k_getRes, field, setting.constraint.stepping_delta))
	{
		setting.constraint.stepping_delta= 1;
	}
	if (!readField(Uvc::k_getDef, field, setting.constraint.default_value))
	{
		setting.constraint.default_value= setting.value;
	}

	int automaticValue= 0;
	setting.constraint.is_automatic= settingControl.bHasAutomaticControl
									 && readField(Uvc::k_getCur, settingControl.automatic, automaticValue)
									 && automaticValue != settingControl.manualValue;
	setting.bSupported= true;
}
