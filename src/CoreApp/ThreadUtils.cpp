// -- includes -----
#include "ThreadUtils.h"

#include <chrono>
#include <thread>

#if defined WIN32 || defined _WIN32 || defined WINCE
#include <windows.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <cstdio>

#include <pthread.h>
#endif

// -- public methods -----
namespace ThreadUtils
{
std::thread::id MAIN_THREAD_ID;

void initMainThreadId() { MAIN_THREAD_ID= std::this_thread::get_id(); }

bool isRunningInMainThread() { return MAIN_THREAD_ID == std::this_thread::get_id(); }

#if defined WIN32 || defined _WIN32 || defined WINCE
const DWORD MS_VC_EXCEPTION= 0x406D1388;

#pragma pack(push, 8)
typedef struct tagTHREADNAME_INFO
{
	DWORD dwType;     // Must be 0x1000.
	LPCSTR szName;    // Pointer to name (in user addr space).
	DWORD dwThreadID; // Thread ID (-1=caller thread).
	DWORD dwFlags;    // Reserved for future use, must be zero.
} THREADNAME_INFO;
#pragma pack(pop)

void setCurrentThreadName(const char* thread_name)
{
	THREADNAME_INFO info;
	info.dwType= 0x1000;
	info.szName= thread_name;
	info.dwThreadID= GetCurrentThreadId();
	info.dwFlags= 0;

	__try
	{
		RaiseException(MS_VC_EXCEPTION, 0, sizeof(info) / sizeof(ULONG_PTR), (ULONG_PTR*)&info);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
}
#elif defined(__linux__)
void setCurrentThreadName(const char* threadName)
{
	if (threadName == nullptr)
		return;

	// The kernel holds 15 characters and refuses a longer name outright, so a
	// long one is cut to fit
	char kernelName[16];
	snprintf(kernelName, sizeof(kernelName), "%s", threadName);
	pthread_setname_np(pthread_self(), kernelName);
}
#elif defined(__APPLE__)
void setCurrentThreadName(const char* threadName)
{
	if (threadName == nullptr)
		return;

	// macOS names only the calling thread, and holds 63 characters
	char kernelName[64];
	snprintf(kernelName, sizeof(kernelName), "%s", threadName);
	pthread_setname_np(kernelName);
}
#else
void setCurrentThreadName(const char* threadName) {}
#endif

void sleepMilliseconds(int milliseconds)
{
#ifdef _MSC_VER
	Sleep(milliseconds);
#else
	if (milliseconds > 0)
		std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
#endif
}
}; // namespace ThreadUtils
