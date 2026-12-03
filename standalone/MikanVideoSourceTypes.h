#pragma once

// Stand-in for the video source types an application supplies to the OPENCV
// set: only the lens distortion coefficients the converters name.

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
