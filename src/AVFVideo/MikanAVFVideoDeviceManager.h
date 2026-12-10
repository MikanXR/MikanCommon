#pragma once

#include "AVFDeviceList.h"
#include "IUsbVideoDevice.h"
#include "IUsbVideoDeviceManager.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

using MikanAVFVideoDevicePtr= std::shared_ptr<class MikanAVFVideoDevice>;

class MikanAVFVideoDeviceManager : public IUsbVideoDeviceManager
{
public:
	MikanAVFVideoDeviceManager()= default;
	virtual ~MikanAVFVideoDeviceManager();

	// IUsbVideoDeviceManager
	virtual void addListener(IUsbVideoDeviceManagerListener* eventListener) override;
	virtual void removeListener(IUsbVideoDeviceManagerListener* eventListener) override;

	virtual bool startup() override;
	virtual void update(float deltaTime) override;
	virtual void shutdown() override;

	virtual size_t getDeviceCount() const override;
	virtual class IUsbVideoDevice* getDeviceByIndex(size_t index) override;
	virtual class IUsbVideoDevice* getDeviceByPath(const char* devicePath) override;

protected:
	void rebuildDeviceList();
	void refreshCameraAccess();

private:
	std::vector<IUsbVideoDeviceManagerListener*> m_eventListeners;
	AVFDeviceList m_deviceList;
	std::map<std::string, MikanAVFVideoDevicePtr> m_deviceMap;

	// The list stays empty until the system grants camera access
	eAVFCameraAccess m_cameraAccess= eAVFCameraAccess::pending;
	float m_cameraAccessPollSeconds= 0.f;
	// Counts down from the last change seen, and the list is rebuilt when it runs out
	float m_rebuildDelaySeconds= -1.f;
};
