#pragma once

#include "MikanMathTypes.h"

// Stand-ins for the video source types an application supplies to the OPENCV
// set: the lens distortion coefficients and the camera intrinsics, with only
// the fields the shared files read.

struct MikanDistortionCoefficients
{
	double k1= 0.0;
	double k2= 0.0;
	double k3= 0.0;
	double k4= 0.0;
	double k5= 0.0;
	double k6= 0.0;
	double p1= 0.0;
	double p2= 0.0;
};

// Sizes in pixels, fields of view in degrees, clip planes in meters
struct MikanBaseIntrinsics
{
	double pixel_width= 0.0;
	double pixel_height= 0.0;
	double aspect_ratio= 0.0;
	double hfov= 0.0;
	double vfov= 0.0;
	double znear= 0.0;
	double zfar= 0.0;
};

// The fields of view are those of the undistorted matrix
struct MikanMonoIntrinsics : public MikanBaseIntrinsics
{
	MikanDistortionCoefficients distortion_coefficients;
	MikanMatrix3d distorted_camera_matrix;
	MikanMatrix3d undistorted_camera_matrix;
};

struct MikanStereoIntrinsics : public MikanBaseIntrinsics
{
	MikanMatrix3d left_camera_matrix;
	MikanMatrix3d right_camera_matrix;
};
