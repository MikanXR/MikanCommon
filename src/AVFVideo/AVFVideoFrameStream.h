#pragma once

#include "AVFDeviceInfo.h"

#include <memory>

/// One capture session on a device in one video mode. Frames are handed to the
/// owning device on the session's own queue.
class AVFVideoFrameStream
{
public:
	enum class State
	{
		Stopped,
		Starting,
		Running,
		Failed
	};

	AVFVideoFrameStream(class MikanAVFVideoDevice* ownerDevice, const AVFDeviceInfo& deviceInfo,
						const AVFDeviceFormatInfo& formatInfo);
	~AVFVideoFrameStream();

	AVFVideoFrameStream(const AVFVideoFrameStream&)= delete;
	AVFVideoFrameStream& operator=(const AVFVideoFrameStream&)= delete;

	/// False when the session could not be built on the device, as when the
	/// camera is gone or the system refuses access to it
	bool getIsValid() const;

	/// Returns at once. The session starts on its own queue, and the state reads
	/// Starting until it is up.
	void start();
	/// Returns once the session has stopped and no frame is in delivery
	void stop();

	State getState() const;

	struct Impl;

private:
	std::unique_ptr<Impl> m_impl;
};
