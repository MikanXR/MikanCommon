#include "MikanAVFVideoDeviceManager.h"

#include "Logger.h"
#include "MikanAVFVideoDevice.h"

#include <algorithm>

namespace
{
// A camera is announced a moment before its formats can be read, and a camera
// with a microphone is announced more than once. Waiting this long after the
// last change turns one plug or unplug into one rebuild.
const float k_rebuildDelaySeconds= 1.f;
// How often an unanswered camera access prompt is looked at again
const float k_cameraAccessPollSeconds= 1.f;
} // namespace

MikanAVFVideoDeviceManager::~MikanAVFVideoDeviceManager() { MikanAVFVideoDeviceManager::shutdown(); }

void MikanAVFVideoDeviceManager::addListener(IUsbVideoDeviceManagerListener* eventListener)
{
	auto it= std::find(m_eventListeners.begin(), m_eventListeners.end(), eventListener);
	if (it == m_eventListeners.end())
	{
		m_eventListeners.push_back(eventListener);
	}
}

void MikanAVFVideoDeviceManager::removeListener(IUsbVideoDeviceManagerListener* eventListener)
{
	auto it= std::find(m_eventListeners.begin(), m_eventListeners.end(), eventListener);
	if (it != m_eventListeners.end())
	{
		m_eventListeners.erase(it);
	}
}

bool MikanAVFVideoDeviceManager::startup()
{
	// A refusal leaves a working manager with no cameras, and so does a prompt nobody
	// has answered yet
	refreshCameraAccess();

	return true;
}

void MikanAVFVideoDeviceManager::refreshCameraAccess()
{
	m_cameraAccess= AVFDeviceList::requestCameraAccess();
	switch (m_cameraAccess)
	{
	case eAVFCameraAccess::granted:
		rebuildDeviceList();
		m_deviceList.startWatching();
		break;
	case eAVFCameraAccess::denied:
		MIKAN_LOG_WARNING("MikanAVFVideoDeviceManager")
			<< "Camera access was not granted, so no cameras are listed. "
			<< "Allow it under System Settings, Privacy & Security, Camera, then restart.";
		break;
	case eAVFCameraAccess::pending:
		break;
	}
}

void MikanAVFVideoDeviceManager::update(float deltaTime)
{
	if (m_cameraAccess == eAVFCameraAccess::pending)
	{
		// The cameras are listed once the user answers the system's prompt
		m_cameraAccessPollSeconds-= deltaTime;
		if (m_cameraAccessPollSeconds <= 0.f)
		{
			m_cameraAccessPollSeconds= k_cameraAccessPollSeconds;
			refreshCameraAccess();
		}
	}

	if (m_cameraAccess != eAVFCameraAccess::granted)
		return;

	if (m_deviceList.pollDevicesChanged())
	{
		m_rebuildDelaySeconds= k_rebuildDelaySeconds;
	}

	if (m_rebuildDelaySeconds >= 0.f)
	{
		m_rebuildDelaySeconds-= deltaTime;
		if (m_rebuildDelaySeconds < 0.f)
		{
			rebuildDeviceList();
		}
	}
}

void MikanAVFVideoDeviceManager::shutdown() { m_deviceList.stopWatching(); }

size_t MikanAVFVideoDeviceManager::getDeviceCount() const { return m_deviceMap.size(); }

IUsbVideoDevice* MikanAVFVideoDeviceManager::getDeviceByIndex(size_t index)
{
	if (index < m_deviceMap.size())
	{
		auto it= m_deviceMap.begin();
		std::advance(it, index);
		return it->second.get();
	}

	return nullptr;
}

IUsbVideoDevice* MikanAVFVideoDeviceManager::getDeviceByPath(const char* devicePath)
{
	auto it= m_deviceMap.find(devicePath);
	if (it != m_deviceMap.end())
	{
		return it->second.get();
	}

	return nullptr;
}

void MikanAVFVideoDeviceManager::rebuildDeviceList()
{
	m_deviceList.rebuild();

	// Remove devices that are no longer present. A camera moved to another port
	// is present under the same path with a new id, and one pulled and returned
	// before the rebuild shows only in that its capture ended. Both are removed
	// too, so the device made for them below starts from a clean state.
	for (auto it= m_deviceMap.begin(); it != m_deviceMap.end();)
	{
		const AVFDeviceInfo* deviceInfo= m_deviceList.findDevice(it->first);
		if (deviceInfo == nullptr || deviceInfo->uniqueId != it->second->getUniqueId() || it->second->hasStreamFailed())
		{
			// Ensure the device is properly shutdown and listeners notified before removal
			it->second->notifyVideoDeviceDisconnected();

			MIKAN_LOG_INFO("MikanAVFVideoDeviceManager") << "Device removed: " << it->first;
			it= m_deviceMap.erase(it);
		}
		else
		{
			++it;
		}
	}

	// Create any new devices that are not already in the map
	for (const AVFDeviceInfo& deviceInfo : m_deviceList.getDevices())
	{
		if (m_deviceMap.find(deviceInfo.devicePath) == m_deviceMap.end())
		{
			m_deviceMap[deviceInfo.devicePath]= std::make_shared<MikanAVFVideoDevice>(deviceInfo);

			MIKAN_LOG_INFO("MikanAVFVideoDeviceManager")
				<< "New device added: " << deviceInfo.friendlyName << " (" << deviceInfo.devicePath << ", "
				<< deviceInfo.formats.size() << " modes)";
		}
	}

	// Notify all listeners that the device list has changed
	for (IUsbVideoDeviceManagerListener* listener : m_eventListeners)
	{
		listener->onConnectedDeviceListChanged();
	}
}
