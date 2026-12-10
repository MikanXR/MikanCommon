#include "MikanAVFVideoDevice.h"

#include "AVFVideoFrameStream.h"
#include "Logger.h"

MikanAVFVideoDevice::MikanAVFVideoDevice(const AVFDeviceInfo& deviceInfo)
	: m_deviceInfo(deviceInfo)
{
}

MikanAVFVideoDevice::~MikanAVFVideoDevice() { MikanAVFVideoDevice::close(); }

// -- Device Listener
void MikanAVFVideoDevice::addListener(IUsbVideoDeviceListener* listener)
{
	std::lock_guard<std::mutex> lock(m_listenerMutex);
	m_listeners.insert(listener);
}

// Takes the same lock the frame fan-out holds, so a listener removed here is
// never entered by a frame that was already being delivered
void MikanAVFVideoDevice::removeListener(IUsbVideoDeviceListener* listener)
{
	std::lock_guard<std::mutex> lock(m_listenerMutex);
	m_listeners.erase(listener);
}

// -- Device Properties
const char* MikanAVFVideoDevice::getDevicePath() const { return m_deviceInfo.devicePath.c_str(); }

const char* MikanAVFVideoDevice::getFriendlyName() const { return m_deviceInfo.friendlyName.c_str(); }

// -- Device Activation
bool MikanAVFVideoDevice::getIsOpen() const { return m_frameStream != nullptr; }

bool MikanAVFVideoDevice::open()
{
	if (getIsOpen())
		return true;

	if (m_currentVideoModeIndex < 0 || m_currentVideoModeIndex >= (int)m_deviceInfo.formats.size())
	{
		MIKAN_LOG_ERROR("MikanAVFVideoDevice::open") << "No video mode is set for " << m_deviceInfo.devicePath;
		return false;
	}

	const AVFDeviceFormatInfo& formatInfo= m_deviceInfo.formats[m_currentVideoModeIndex];

	std::unique_ptr<AVFVideoFrameStream> frameStream=
		std::make_unique<AVFVideoFrameStream>(this, m_deviceInfo, formatInfo);
	if (!frameStream->getIsValid())
		return false;

	m_frameStream= std::move(frameStream);

	// A camera with no USB video control interface, such as the built-in one,
	// opens with every setting unsupported
	if (m_deviceInfo.bIsUsbDevice && m_cameraControl.open(m_deviceInfo.usbLocation))
	{
		m_cameraControl.disableAutoExposurePriority();
	}

	MIKAN_LOG_INFO("MikanAVFVideoDevice::open")
		<< "Opened " << m_deviceInfo.friendlyName << " in mode " << formatInfo.modeName
		<< (m_cameraControl.getIsOpen() ? " with camera settings" : " without camera settings");

	return true;
}

void MikanAVFVideoDevice::close()
{
	// Stopping waits out the capture queue, so no frame is in delivery once this returns
	if (m_frameStream)
	{
		m_frameStream->stop();
		m_frameStream.reset();
	}

	m_cameraControl.close();
}

// -- Video Mode
size_t MikanAVFVideoDevice::getAvailableVideoModesCount() const { return m_deviceInfo.formats.size(); }

bool MikanAVFVideoDevice::getVideoModeProperties(size_t index, UsbVideoModeProperties& outProperties) const
{
	if (index >= m_deviceInfo.formats.size())
		return false;

	const AVFDeviceFormatInfo& formatInfo= m_deviceInfo.formats[index];

	outProperties.index= index;
	outProperties.name= formatInfo.modeName.c_str();
	outProperties.width= formatInfo.width;
	outProperties.height= formatInfo.height;
	outProperties.frame_rate_numerator= formatInfo.frameRateNumerator;
	outProperties.frame_rate_demonenator= formatInfo.frameRateDenominator;
	outProperties.format= formatInfo.formatName.c_str();
	outProperties.colorimetry= formatInfo.colorimetry;

	return true;
}

int MikanAVFVideoDevice::getVideoModeIndex() const { return m_currentVideoModeIndex; }

const char* MikanAVFVideoDevice::getVideoModeName() const
{
	if (m_currentVideoModeIndex >= 0 && m_currentVideoModeIndex < (int)m_deviceInfo.formats.size())
	{
		return m_deviceInfo.formats[m_currentVideoModeIndex].modeName.c_str();
	}

	return nullptr;
}

bool MikanAVFVideoDevice::setVideoModeByName(const char* szVideoModeName)
{
	if (szVideoModeName == nullptr)
		return false;

	const int desiredModeIndex= m_deviceInfo.findFormatByName(szVideoModeName);
	if (desiredModeIndex < 0)
		return false;

	return setVideoModeByIndex((size_t)desiredModeIndex);
}

bool MikanAVFVideoDevice::setVideoModeByIndex(size_t desiredModeIndex)
{
	if ((int)desiredModeIndex == m_currentVideoModeIndex || desiredModeIndex >= m_deviceInfo.formats.size())
		return false;

	// A mode is applied when the device is opened, so the owner reopens after this
	close();

	m_currentVideoModeIndex= (int)desiredModeIndex;

	notifyVideoModePropertiesChanged();

	return true;
}

// -- Camera Settings
bool MikanAVFVideoDevice::isVideoSettingSupported(const eVideoSettingType property_type) const
{
	VideoSettingConstraint constraint;

	return getVideoSettingConstraint(property_type, constraint) && constraint.max_value > constraint.min_value;
}

bool MikanAVFVideoDevice::getVideoSettingConstraint(const eVideoSettingType property_type,
													VideoSettingConstraint& outConstraint) const
{
	return m_cameraControl.getIsOpen() && m_cameraControl.getConstraint(property_type, outConstraint);
}

void MikanAVFVideoDevice::setVideoSetting(const eVideoSettingType property_type, int desired_value)
{
	VideoSettingConstraint constraint;
	if (!getVideoSettingConstraint(property_type, constraint))
		return;

	if (!m_cameraControl.setValue(property_type, desired_value))
	{
		MIKAN_LOG_WARNING("MikanAVFVideoDevice::setVideoSetting")
			<< m_deviceInfo.friendlyName << " refused setting " << (int)property_type << " = " << desired_value;
	}
}

int MikanAVFVideoDevice::getVideoSetting(const eVideoSettingType property_type) const
{
	return m_cameraControl.getIsOpen() ? m_cameraControl.getValue(property_type) : 0;
}

// -- Video Streaming
eVideoStreamingStatus MikanAVFVideoDevice::startVideoStream()
{
	if (!getIsOpen())
		return eVideoStreamingStatus::failed;

	m_frameStream->start();

	return getVideoStreamingStatus();
}

eVideoStreamingStatus MikanAVFVideoDevice::getVideoStreamingStatus() const
{
	if (!getIsOpen())
		return eVideoStreamingStatus::failed;

	switch (m_frameStream->getState())
	{
	case AVFVideoFrameStream::State::Running:
		return eVideoStreamingStatus::started;
	case AVFVideoFrameStream::State::Starting:
		return eVideoStreamingStatus::pendingStart;
	case AVFVideoFrameStream::State::Stopped:
		return eVideoStreamingStatus::stopped;
	case AVFVideoFrameStream::State::Failed:
	default:
		return eVideoStreamingStatus::failed;
	}
}

void MikanAVFVideoDevice::stopVideoStream()
{
	if (getIsOpen())
	{
		m_frameStream->stop();
	}
}

bool MikanAVFVideoDevice::hasStreamFailed() const
{
	return m_frameStream && m_frameStream->getState() == AVFVideoFrameStream::State::Failed;
}

// The main thread notifications walk a copy of the set, since a listener may
// remove itself in response
void MikanAVFVideoDevice::notifyVideoDeviceDisconnected()
{
	close();

	std::set<IUsbVideoDeviceListener*> listeners;
	{
		std::lock_guard<std::mutex> lock(m_listenerMutex);
		listeners= m_listeners;
	}
	for (IUsbVideoDeviceListener* listener : listeners)
	{
		listener->notifyVideoDeviceDisconnected(this);
	}
}

void MikanAVFVideoDevice::notifyVideoModePropertiesChanged()
{
	std::set<IUsbVideoDeviceListener*> listeners;
	{
		std::lock_guard<std::mutex> lock(m_listenerMutex);
		listeners= m_listeners;
	}
	for (IUsbVideoDeviceListener* listener : listeners)
	{
		listener->notifyVideoModePropertiesChanged(this);
	}
}

void MikanAVFVideoDevice::notifyVideoFrameReceived(const UsbVideoFrameBuffer& bufferInfo)
{
	std::lock_guard<std::mutex> lock(m_listenerMutex);
	for (IUsbVideoDeviceListener* listener : m_listeners)
	{
		listener->notifyVideoFrameReceived(bufferInfo);
	}
}
