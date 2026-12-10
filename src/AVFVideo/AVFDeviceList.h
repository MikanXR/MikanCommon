#pragma once

#include "AVFDeviceInfo.h"

#include <memory>
#include <string>
#include <vector>

/// Where the system's camera permission stands for this process
enum class eAVFCameraAccess
{
	granted,
	denied,
	pending
};

/// The capture devices present right now, as AVFoundation lists them
class AVFDeviceList
{
public:
	AVFDeviceList();
	~AVFDeviceList();

	AVFDeviceList(const AVFDeviceList&)= delete;
	AVFDeviceList& operator=(const AVFDeviceList&)= delete;

	/// Where camera access stands. The first call asks the system, which on a Mac that
	/// has not been asked puts its prompt up. The answer is pending until the user gives
	/// it, so nothing waits here, and later calls cost nothing.
	static eAVFCameraAccess requestCameraAccess();

	void rebuild();

	const std::vector<AVFDeviceInfo>& getDevices() const { return m_devices; }
	const AVFDeviceInfo* findDevice(const std::string& devicePath) const;

	/// Starts noting cameras arriving and leaving
	void startWatching();
	void stopWatching();
	/// True once after any camera arrived or left since the last call
	bool pollDevicesChanged();

private:
	std::vector<AVFDeviceInfo> m_devices;

	struct Watcher;
	std::unique_ptr<Watcher> m_watcher;
};
