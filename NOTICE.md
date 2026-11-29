# Origins and borrowed code

## Where these sources came from

The files under `src/` were extracted from [MikanXR](https://github.com/MikanXR/MikanXR) at `039d1708` and [MikanTrack](https://github.com/MikanXR/MikanTrack) at `66271429`, by the same author, and merged where the two copies had diverged. MikanXR's versions are the base. From MikanTrack came the zero-padded log timestamp, `openFileWithDefaultApplication`, `UsbDeviceIds`, the UVC auto exposure priority control, and the camera sample profiler zone.

## Adapted third-party code

- `src/WMFVideo/WMFDeviceList.cpp`: device enumeration adapted from Evgeny Pereguda's CodeProject article "Capturing Video from Web-camera on Windows 7 and 8 by using Media Foundation" (https://www.codeproject.com/Tips/559437/Capturing-Video-from-Web-camera-on-Windows-and-by). The file header names it.
