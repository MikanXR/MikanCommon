#include "AVFVideoFrameStream.h"

#include "Logger.h"
#include "MikanAVFVideoDevice.h"

#include <atomic>
#include <cstring>
#include <string>
#include <vector>

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#if !__has_feature(objc_arc)
#error "The AVFVideo set compiles with automatic reference counting (-fobjc-arc)"
#endif

@interface MikanAVFFrameDelegate : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
// Not owned. The stream detaches the delegate and drains the frame queue before it goes away.
@property(nonatomic, assign) AVFVideoFrameStream::Impl* streamImpl;
@end

struct AVFVideoFrameStream::Impl
{
	MikanAVFVideoDevice* ownerDevice= nullptr;
	AVFDeviceFormatInfo formatInfo;
	std::string friendlyName;

	// Shared with the notification blocks, which can run after the stream is gone
	std::shared_ptr<std::atomic<State>> state= std::make_shared<std::atomic<State>>(State::Stopped);

	AVCaptureDevice* captureDevice= nil;
	AVCaptureSession* session= nil;
	AVCaptureVideoDataOutput* output= nil;
	MikanAVFFrameDelegate* frameDelegate= nil;
	// Starting and stopping the session block, so they run here and not on the caller
	dispatch_queue_t sessionQueue= nullptr;
	dispatch_queue_t frameQueue= nullptr;
	id runtimeErrorObserver= nil;
	id disconnectedObserver= nil;

	// Holds a two plane frame whose planes do not sit in one block
	std::vector<uint8_t> packedFrame;

	bool build(const AVFDeviceInfo& deviceInfo);
	void teardown();
	void startOnSessionQueue();
	void deliverFrame(CVPixelBufferRef pixelBuffer);
	void fail(const std::string& reason);
};

@implementation MikanAVFFrameDelegate
- (void)captureOutput:(AVCaptureOutput*)output
	didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
		   fromConnection:(AVCaptureConnection*)connection
{
	CVPixelBufferRef pixelBuffer= CMSampleBufferGetImageBuffer(sampleBuffer);
	if (pixelBuffer != nullptr && self.streamImpl != nullptr)
	{
		self.streamImpl->deliverFrame(pixelBuffer);
	}
}
@end

bool AVFVideoFrameStream::Impl::build(const AVFDeviceInfo& deviceInfo)
{
	friendlyName= deviceInfo.friendlyName;

	captureDevice= [AVCaptureDevice deviceWithUniqueID:@(deviceInfo.uniqueId.c_str())];
	if (captureDevice == nil)
	{
		MIKAN_LOG_ERROR("AVFVideoFrameStream") << friendlyName << " is not present";
		return false;
	}

	NSError* error= nil;
	AVCaptureDeviceInput* input= [AVCaptureDeviceInput deviceInputWithDevice:captureDevice error:&error];
	if (input == nil)
	{
		// Another program holding the camera, or camera access refused in Privacy settings
		MIKAN_LOG_ERROR("AVFVideoFrameStream")
			<< "Unable to open " << friendlyName << ": "
			<< (error != nil ? error.localizedDescription.UTF8String : "unknown error");
		return false;
	}

	session= [[AVCaptureSession alloc] init];
	output= [[AVCaptureVideoDataOutput alloc] init];
	output.videoSettings= @{(id)kCVPixelBufferPixelFormatTypeKey : @(formatInfo.deliveredPixelFormat)};
	// A frame the editor has no time for is dropped, not queued behind the next
	output.alwaysDiscardsLateVideoFrames= YES;

	sessionQueue= dispatch_queue_create("org.mikanxr.avfvideo.session", DISPATCH_QUEUE_SERIAL);
	frameQueue= dispatch_queue_create("org.mikanxr.avfvideo.frames", DISPATCH_QUEUE_SERIAL);
	frameDelegate= [[MikanAVFFrameDelegate alloc] init];
	frameDelegate.streamImpl= this;
	[output setSampleBufferDelegate:frameDelegate queue:frameQueue];

	if (![session canAddInput:input] || ![session canAddOutput:output])
	{
		MIKAN_LOG_ERROR("AVFVideoFrameStream") << "Unable to build a capture session on " << friendlyName;
		return false;
	}

	[session beginConfiguration];
	[session addInput:input];
	[session addOutput:output];
	[session commitConfiguration];

	// A camera pulled mid-stream ends the session, which is what tells the manager it left
	std::shared_ptr<std::atomic<State>> sharedState= state;
	const std::string deviceName= friendlyName;
	void (^noteFailure)(NSNotification*)= ^(NSNotification* notification) {
		if (sharedState->exchange(State::Failed) != State::Failed)
		{
			MIKAN_LOG_WARNING("AVFVideoFrameStream")
				<< "Capture ended on " << deviceName << " (" << notification.name.UTF8String << ")";
		}
	};

	NSNotificationCenter* notificationCenter= [NSNotificationCenter defaultCenter];
	runtimeErrorObserver= [notificationCenter addObserverForName:AVCaptureSessionRuntimeErrorNotification
														  object:session
														   queue:nil
													  usingBlock:noteFailure];
	disconnectedObserver= [notificationCenter addObserverForName:AVCaptureDeviceWasDisconnectedNotification
														  object:captureDevice
														   queue:nil
													  usingBlock:noteFailure];

	return true;
}

void AVFVideoFrameStream::Impl::teardown()
{
	NSNotificationCenter* notificationCenter= [NSNotificationCenter defaultCenter];
	if (runtimeErrorObserver != nil)
	{
		[notificationCenter removeObserver:runtimeErrorObserver];
		runtimeErrorObserver= nil;
	}
	if (disconnectedObserver != nil)
	{
		[notificationCenter removeObserver:disconnectedObserver];
		disconnectedObserver= nil;
	}

	if (output != nil && frameQueue != nullptr)
	{
		[output setSampleBufferDelegate:nil queue:nullptr];
		// Lets a frame that was already on the queue finish
		dispatch_sync(frameQueue, ^{
					  });
	}

	session= nil;
	output= nil;
	frameDelegate= nil;
	captureDevice= nil;
}

void AVFVideoFrameStream::Impl::fail(const std::string& reason)
{
	// A stream that was stopped stays stopped, whatever its last step ran into
	State current= state->load();
	while (current != State::Failed && current != State::Stopped)
	{
		if (state->compare_exchange_weak(current, State::Failed))
		{
			MIKAN_LOG_ERROR("AVFVideoFrameStream") << friendlyName << ": " << reason;
			return;
		}
	}
}

void AVFVideoFrameStream::Impl::startOnSessionQueue()
{
	// A stop that came in behind the start wins
	if (state->load() != State::Starting)
		return;

	NSArray<AVCaptureDeviceFormat*>* nativeFormats= captureDevice.formats;
	if (formatInfo.nativeFormatIndex >= nativeFormats.count)
	{
		fail("the camera no longer lists mode " + formatInfo.modeName);
		return;
	}
	AVCaptureDeviceFormat* nativeFormat= nativeFormats[formatInfo.nativeFormatIndex];

	NSError* error= nil;
	if (![captureDevice lockForConfiguration:&error])
	{
		fail(std::string("unable to configure the camera: ")
			 + (error != nil ? error.localizedDescription.UTF8String : "unknown error"));
		return;
	}

	// The session takes the device's format only while the configuration lock is
	// held across its start. Released before, the session's own preset replaces it.
	@try
	{
		captureDevice.activeFormat= nativeFormat;

		// A frame duration has to be one the format lists, exactly as listed
		for (AVFrameRateRange* frameRateRange in nativeFormat.videoSupportedFrameRateRanges)
		{
			const CMTime frameDuration= frameRateRange.minFrameDuration;
			if (frameDuration.timescale == formatInfo.frameDurationTimescale
				&& frameDuration.value == formatInfo.frameDurationValue)
			{
				captureDevice.activeVideoMinFrameDuration= frameDuration;
				captureDevice.activeVideoMaxFrameDuration= frameDuration;
				break;
			}
		}

		[session startRunning];
	}
	@catch (NSException* exception)
	{
		[captureDevice unlockForConfiguration];
		fail(std::string("the camera would not take mode ") + formatInfo.modeName + ": "
			 + exception.reason.UTF8String);
		return;
	}
	[captureDevice unlockForConfiguration];

	if (!session.isRunning)
	{
		fail("the capture session did not start");
		return;
	}

	State expectedState= State::Starting;
	state->compare_exchange_strong(expectedState, State::Running);
}

void AVFVideoFrameStream::Impl::deliverFrame(CVPixelBufferRef pixelBuffer)
{
	const State currentState= state->load();
	if (currentState != State::Running && currentState != State::Starting)
		return;

	const size_t width= CVPixelBufferGetWidth(pixelBuffer);
	const size_t height= CVPixelBufferGetHeight(pixelBuffer);
	const uint32_t pixelFormat= CVPixelBufferGetPixelFormatType(pixelBuffer);
	if ((int)width != formatInfo.width || (int)height != formatInfo.height
		|| pixelFormat != formatInfo.deliveredPixelFormat)
	{
		fail("frames arrive as " + std::to_string(width) + "x" + std::to_string(height) + ", not as mode "
			 + formatInfo.modeName);
		return;
	}

	if (CVPixelBufferLockBaseAddress(pixelBuffer, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
		return;

	UsbVideoFrameBuffer frameBuffer= {};

	if (pixelFormat == AVFFormatUtils::k_pixelFormatYUY2)
	{
		const size_t stride= CVPixelBufferGetBytesPerRow(pixelBuffer);

		frameBuffer.data= static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(pixelBuffer));
		frameBuffer.byte_count= stride * height;
		frameBuffer.sections[0]= {(int)width, (int)height, stride, 0, stride * height};
		frameBuffer.section_count= 1;
		frameBuffer.data_format= eUSBVideoFrameBufferFormat::USBVideo_YUY2;
	}
	else
	{
		const uint8_t* luma= static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pixelBuffer, 0));
		const uint8_t* chroma= static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pixelBuffer, 1));
		const size_t lumaStride= CVPixelBufferGetBytesPerRowOfPlane(pixelBuffer, 0);
		const size_t chromaStride= CVPixelBufferGetBytesPerRowOfPlane(pixelBuffer, 1);
		const size_t chromaHeight= CVPixelBufferGetHeightOfPlane(pixelBuffer, 1);
		const size_t lumaByteCount= lumaStride * height;
		const size_t chromaByteCount= chromaStride * chromaHeight;

		// The frame buffer names both planes as offsets into one block. The two
		// planes of a pixel buffer usually are one block, and are copied into one when not.
		size_t chromaOffset= lumaByteCount;
		if (chroma >= luma + lumaByteCount)
		{
			chromaOffset= (size_t)(chroma - luma);
			frameBuffer.data= luma;
		}
		else
		{
			packedFrame.resize(lumaByteCount + chromaByteCount);
			memcpy(packedFrame.data(), luma, lumaByteCount);
			memcpy(packedFrame.data() + lumaByteCount, chroma, chromaByteCount);
			frameBuffer.data= packedFrame.data();
		}

		frameBuffer.byte_count= chromaOffset + chromaByteCount;
		frameBuffer.sections[0]= {(int)width, (int)height, lumaStride, 0, lumaByteCount};
		frameBuffer.sections[1]= {(int)width, (int)chromaHeight, chromaStride, chromaOffset, chromaByteCount};
		frameBuffer.section_count= 2;
		frameBuffer.data_format= eUSBVideoFrameBufferFormat::USBVideo_NV12;
	}

	ownerDevice->notifyVideoFrameReceived(frameBuffer);

	CVPixelBufferUnlockBaseAddress(pixelBuffer, kCVPixelBufferLock_ReadOnly);
}

AVFVideoFrameStream::AVFVideoFrameStream(MikanAVFVideoDevice* ownerDevice, const AVFDeviceInfo& deviceInfo,
										 const AVFDeviceFormatInfo& formatInfo)
	: m_impl(std::make_unique<Impl>())
{
	m_impl->ownerDevice= ownerDevice;
	m_impl->formatInfo= formatInfo;

	@autoreleasepool
	{
		if (!m_impl->build(deviceInfo))
		{
			m_impl->teardown();
		}
	}
}

AVFVideoFrameStream::~AVFVideoFrameStream()
{
	stop();

	@autoreleasepool
	{
		m_impl->teardown();
	}
}

bool AVFVideoFrameStream::getIsValid() const { return m_impl->session != nil; }

void AVFVideoFrameStream::start()
{
	if (!getIsValid())
		return;

	State expectedState= State::Stopped;
	if (!m_impl->state->compare_exchange_strong(expectedState, State::Starting))
		return;

	Impl* impl= m_impl.get();
	dispatch_async(impl->sessionQueue, ^{
		@autoreleasepool
		{
			impl->startOnSessionQueue();
		}
	});
}

void AVFVideoFrameStream::stop()
{
	if (!getIsValid())
		return;

	// A stream that failed stays failed, which is how a pulled camera is told from a stopped one
	State expectedState= State::Running;
	if (!m_impl->state->compare_exchange_strong(expectedState, State::Stopped))
	{
		expectedState= State::Starting;
		m_impl->state->compare_exchange_strong(expectedState, State::Stopped);
	}

	// Waits out a start still in progress, then stops the session
	Impl* impl= m_impl.get();
	dispatch_sync(impl->sessionQueue, ^{
		if (impl->session.isRunning)
		{
			[impl->session stopRunning];
		}
	});

	// Lets a frame that was already on the queue finish, so none is in delivery after this
	dispatch_sync(impl->frameQueue, ^{
				  });
}

AVFVideoFrameStream::State AVFVideoFrameStream::getState() const { return m_impl->state->load(); }
