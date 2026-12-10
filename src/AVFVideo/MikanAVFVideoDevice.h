#pragma once

#include "AVFDeviceInfo.h"
#include "IUsbVideoDevice.h"
#include "UvcCameraControl.h"

#include <memory>
#include <mutex>
#include <set>

class MikanAVFVideoDevice : public IUsbVideoDevice
{
public:
	explicit MikanAVFVideoDevice(const AVFDeviceInfo& deviceInfo);
	virtual ~MikanAVFVideoDevice();

	// -- Device Listener
	virtual void addListener(IUsbVideoDeviceListener* listener) override;
	virtual void removeListener(IUsbVideoDeviceListener* listener) override;

	// -- Device Properties
	virtual const char* getDevicePath() const override;
	virtual const char* getFriendlyName() const override;

	// -- Device Activation
	virtual bool getIsOpen() const override;
	virtual bool open() override;
	virtual void close() override;

	// -- Video Mode
	virtual size_t getAvailableVideoModesCount() const override;
	virtual bool getVideoModeProperties(size_t index, UsbVideoModeProperties& outProperties) const override;
	virtual int getVideoModeIndex() const override;
	virtual const char* getVideoModeName() const override;
	virtual bool setVideoModeByName(const char* szVideoModeName) override;
	virtual bool setVideoModeByIndex(size_t index) override;

	// -- Camera Settings
	virtual bool isVideoSettingSupported(const eVideoSettingType property_type) const override;
	virtual bool getVideoSettingConstraint(const eVideoSettingType property_type,
										   VideoSettingConstraint& outConstraint) const override;
	virtual void setVideoSetting(const eVideoSettingType property_type, int desired_value) override;
	virtual int getVideoSetting(const eVideoSettingType property_type) const override;

	// -- Video Streaming
	virtual eVideoStreamingStatus startVideoStream() override;
	virtual eVideoStreamingStatus getVideoStreamingStatus() const override;
	virtual void stopVideoStream() override;

	/// AVFoundation's id for the camera, which changes when it moves to another USB port
	const std::string& getUniqueId() const { return m_deviceInfo.uniqueId; }

	/// True once capture has ended on its own, which is how an unplugged camera shows up
	bool hasStreamFailed() const;

	void notifyVideoDeviceDisconnected();
	void notifyVideoFrameReceived(const UsbVideoFrameBuffer& bufferInfo);

protected:
	void notifyVideoModePropertiesChanged();

private:
	AVFDeviceInfo m_deviceInfo;
	int m_currentVideoModeIndex= -1;
	std::unique_ptr<class AVFVideoFrameStream> m_frameStream;
	// Open while the device is, on a camera that has a USB video control interface
	UvcCameraControl m_cameraControl;

	// Mutated on the main thread, walked on the capture queue for every frame
	std::mutex m_listenerMutex;
	std::set<IUsbVideoDeviceListener*> m_listeners;
};
