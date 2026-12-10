#include "AVFDeviceList.h"

#include "Logger.h"
#include "UvcCameraControl.h"

#include <atomic>

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>

#if !__has_feature(objc_arc)
#error "The AVFVideo set compiles with automatic reference counting (-fobjc-arc)"
#endif

namespace
{

NSArray<AVCaptureDevice*>* copyVideoDevices()
{
	AVCaptureDeviceDiscoverySession* discoverySession= [AVCaptureDeviceDiscoverySession
		discoverySessionWithDeviceTypes:@[
			AVCaptureDeviceTypeBuiltInWideAngleCamera, AVCaptureDeviceTypeExternal,
			AVCaptureDeviceTypeContinuityCamera
		]
							  mediaType:AVMediaTypeVideo
							   position:AVCaptureDevicePositionUnspecified];

	return discoverySession.devices;
}

VideoColorimetry makeColorimetry(CMFormatDescriptionRef formatDescription, uint32_t deliveredPixelFormat)
{
	VideoColorimetry colorimetry= {eVideoColorMatrix::BT601, eVideoTransferFunction::SRGB, false};

	CFTypeRef matrix= CMFormatDescriptionGetExtension(formatDescription, kCMFormatDescriptionExtension_YCbCrMatrix);
	if (matrix != nullptr && CFGetTypeID(matrix) == CFStringGetTypeID())
	{
		CFStringRef matrixName= static_cast<CFStringRef>(matrix);
		if (CFEqual(matrixName, kCMFormatDescriptionYCbCrMatrix_ITU_R_709_2))
		{
			colorimetry.colorMatrix= eVideoColorMatrix::BT709;
		}
		else if (CFEqual(matrixName, kCMFormatDescriptionYCbCrMatrix_ITU_R_2020))
		{
			colorimetry.colorMatrix= eVideoColorMatrix::BT2020_10;
		}
		else if (CFEqual(matrixName, kCMFormatDescriptionYCbCrMatrix_SMPTE_240M_1995))
		{
			colorimetry.colorMatrix= eVideoColorMatrix::SMPTE240M;
		}
	}

	CFTypeRef transfer=
		CMFormatDescriptionGetExtension(formatDescription, kCMFormatDescriptionExtension_TransferFunction);
	if (transfer != nullptr && CFGetTypeID(transfer) == CFStringGetTypeID())
	{
		CFStringRef transferName= static_cast<CFStringRef>(transfer);
		if (CFEqual(transferName, kCMFormatDescriptionTransferFunction_ITU_R_709_2))
		{
			colorimetry.transferFunction= eVideoTransferFunction::BT709;
		}
		else if (CFEqual(transferName, kCMFormatDescriptionTransferFunction_SMPTE_240M_1995))
		{
			colorimetry.transferFunction= eVideoTransferFunction::SPMTE_240M;
		}
		else if (CFEqual(transferName, kCMFormatDescriptionTransferFunction_SMPTE_ST_2084_PQ))
		{
			colorimetry.transferFunction= eVideoTransferFunction::SMPTE_2084;
		}
		else if (CFEqual(transferName, kCMFormatDescriptionTransferFunction_Linear))
		{
			colorimetry.transferFunction= eVideoTransferFunction::Gamma_1_0;
		}
	}

	colorimetry.isFullRange= deliveredPixelFormat == AVFFormatUtils::k_pixelFormatNV12FullRange;

	return colorimetry;
}

void appendFormatModes(AVCaptureDevice* captureDevice, AVFDeviceInfo& deviceInfo)
{
	NSArray<AVCaptureDeviceFormat*>* nativeFormats= captureDevice.formats;
	for (NSUInteger nativeFormatIndex= 0; nativeFormatIndex < nativeFormats.count; ++nativeFormatIndex)
	{
		AVCaptureDeviceFormat* nativeFormat= nativeFormats[nativeFormatIndex];
		CMFormatDescriptionRef formatDescription= nativeFormat.formatDescription;
		const CMVideoDimensions dimensions= CMVideoFormatDescriptionGetDimensions(formatDescription);
		const uint32_t deliveredPixelFormat=
			AVFFormatUtils::getDeliveredPixelFormat(CMFormatDescriptionGetMediaSubType(formatDescription));
		const char* formatName= AVFFormatUtils::getSupportedFormatName(deliveredPixelFormat);
		if (formatName == nullptr || dimensions.width <= 0 || dimensions.height <= 0)
			continue;

		// One mode at the top of each frame rate range. A USB camera lists each
		// of its rates as a range of one.
		for (AVFrameRateRange* frameRateRange in nativeFormat.videoSupportedFrameRateRanges)
		{
			const CMTime frameDuration= frameRateRange.minFrameDuration;
			if (!CMTIME_IS_NUMERIC(frameDuration) || frameDuration.value <= 0)
				continue;

			AVFDeviceFormatInfo formatInfo;
			formatInfo.nativeFormatIndex= (size_t)nativeFormatIndex;
			formatInfo.deliveredPixelFormat= deliveredPixelFormat;
			formatInfo.formatName= formatName;
			formatInfo.width= dimensions.width;
			formatInfo.height= dimensions.height;
			formatInfo.frameDurationValue= frameDuration.value;
			formatInfo.frameDurationTimescale= frameDuration.timescale;
			AVFFormatUtils::makeFrameRate(frameDuration.value, frameDuration.timescale, formatInfo.frameRateNumerator,
										  formatInfo.frameRateDenominator);
			formatInfo.modeName=
				AVFFormatUtils::makeVideoModeName(formatInfo.width, formatInfo.height, formatInfo.frameRateNumerator,
												  formatInfo.frameRateDenominator, formatInfo.formatName);
			formatInfo.colorimetry= makeColorimetry(formatDescription, deliveredPixelFormat);

			// Two native formats can come out as one mode, since everything but
			// packed 4:2:2 is delivered as NV12. The first one listed is kept.
			if (deviceInfo.findFormatByName(formatInfo.modeName) < 0)
			{
				deviceInfo.formats.push_back(formatInfo);
			}
		}
	}
}
} // namespace

struct AVFDeviceList::Watcher
{
	// Shared with the notification blocks, which can run after the list is gone
	std::shared_ptr<std::atomic<bool>> devicesChanged= std::make_shared<std::atomic<bool>>(false);
	id connectedObserver= nil;
	id disconnectedObserver= nil;
};

AVFDeviceList::AVFDeviceList()
	: m_watcher(std::make_unique<Watcher>())
{
}

AVFDeviceList::~AVFDeviceList() { stopWatching(); }

eAVFCameraAccess AVFDeviceList::requestCameraAccess()
{
	// The system is asked once. Its answer arrives on a queue of its own and is read from
	// here on every later call, since each look at the status is a request to the privacy
	// daemon, and a process the system will not prompt for is refused through the handler
	// with its status left undetermined.
	static std::atomic<bool> s_bRequested{false};
	static std::atomic<eAVFCameraAccess> s_answer{eAVFCameraAccess::pending};

	if (!s_bRequested.exchange(true))
	{
		switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo])
		{
		case AVAuthorizationStatusAuthorized:
			s_answer= eAVFCameraAccess::granted;
			break;
		case AVAuthorizationStatusNotDetermined:
			[AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
									 completionHandler:^(BOOL bGranted) {
										 s_answer= bGranted ? eAVFCameraAccess::granted : eAVFCameraAccess::denied;
									 }];
			break;
		default:
			s_answer= eAVFCameraAccess::denied;
			break;
		}
	}

	return s_answer;
}

void AVFDeviceList::rebuild()
{
	m_devices.clear();

	@autoreleasepool
	{
		for (AVCaptureDevice* captureDevice in copyVideoDevices())
		{
			AVFDeviceInfo deviceInfo;
			deviceInfo.uniqueId= captureDevice.uniqueID.UTF8String;
			deviceInfo.friendlyName= captureDevice.localizedName.UTF8String;
			deviceInfo.bIsUsbDevice= AVFFormatUtils::parseUsbLocation(deviceInfo.uniqueId, deviceInfo.usbLocation);

			std::string serialNumber;
			if (deviceInfo.bIsUsbDevice && UvcCameraControl::findSerialNumber(deviceInfo.usbLocation, serialNumber))
			{
				deviceInfo.devicePath= AVFFormatUtils::makeUsbDevicePath(
					deviceInfo.usbLocation.vendorId, deviceInfo.usbLocation.productId, serialNumber);
			}
			else
			{
				deviceInfo.devicePath= AVFFormatUtils::makeUniqueIdDevicePath(deviceInfo.uniqueId);
			}

			// Two cameras of one model that report the same serial number are told
			// apart by their ports
			if (findDevice(deviceInfo.devicePath) != nullptr)
			{
				deviceInfo.devicePath= AVFFormatUtils::makeUniqueIdDevicePath(deviceInfo.uniqueId);
			}

			appendFormatModes(captureDevice, deviceInfo);

			if (!deviceInfo.formats.empty())
			{
				m_devices.push_back(deviceInfo);
			}
		}
	}
}

const AVFDeviceInfo* AVFDeviceList::findDevice(const std::string& devicePath) const
{
	for (const AVFDeviceInfo& deviceInfo : m_devices)
	{
		if (deviceInfo.devicePath == devicePath)
		{
			return &deviceInfo;
		}
	}

	return nullptr;
}

void AVFDeviceList::startWatching()
{
	stopWatching();

	std::shared_ptr<std::atomic<bool>> devicesChanged= m_watcher->devicesChanged;
	void (^noteChange)(NSNotification*)= ^(NSNotification*) {
		*devicesChanged= true;
	};

	NSNotificationCenter* notificationCenter= [NSNotificationCenter defaultCenter];
	m_watcher->connectedObserver= [notificationCenter addObserverForName:AVCaptureDeviceWasConnectedNotification
																  object:nil
																   queue:nil
															  usingBlock:noteChange];
	m_watcher->disconnectedObserver= [notificationCenter addObserverForName:AVCaptureDeviceWasDisconnectedNotification
																	 object:nil
																	  queue:nil
																 usingBlock:noteChange];
}

void AVFDeviceList::stopWatching()
{
	NSNotificationCenter* notificationCenter= [NSNotificationCenter defaultCenter];
	if (m_watcher->connectedObserver != nil)
	{
		[notificationCenter removeObserver:m_watcher->connectedObserver];
		m_watcher->connectedObserver= nil;
	}
	if (m_watcher->disconnectedObserver != nil)
	{
		[notificationCenter removeObserver:m_watcher->disconnectedObserver];
		m_watcher->disconnectedObserver= nil;
	}
}

bool AVFDeviceList::pollDevicesChanged() { return m_watcher->devicesChanged->exchange(false); }
