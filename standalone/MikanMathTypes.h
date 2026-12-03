#pragma once

// Stand-ins for the math types an application supplies to the OPENCV set. Each
// application has its own header of this name. These hold only the types the
// converters name, with the field names and the column-major matrix storage
// the converters read.

struct MikanVector3f
{
	float x= 0;
	float y= 0;
	float z= 0;
};

struct MikanVector3d
{
	double x= 0;
	double y= 0;
	double z= 0;
};

// Angles in degrees
struct MikanRotator3f
{
	float x_angle= 0;
	float y_angle= 0;
	float z_angle= 0;
};

struct MikanQuatf
{
	float w= 1;
	float x= 0;
	float y= 0;
	float z= 0;
};

struct MikanQuatd
{
	double w= 1;
	double x= 0;
	double y= 0;
	double z= 0;
};

// Four columns of four, x then y then z then w
struct MikanMatrix4f
{
	float x0= 1;
	float x1= 0;
	float x2= 0;
	float x3= 0;
	float y0= 0;
	float y1= 1;
	float y2= 0;
	float y3= 0;
	float z0= 0;
	float z1= 0;
	float z2= 1;
	float z3= 0;
	float w0= 0;
	float w1= 0;
	float w2= 0;
	float w3= 1;
};

// Three columns of three, x then y then z
struct MikanMatrix3d
{
	double x0= 1;
	double x1= 0;
	double x2= 0;
	double y0= 0;
	double y1= 1;
	double y2= 0;
	double z0= 0;
	double z1= 0;
	double z2= 1;
};

// Twelve doubles, which the converters read as four columns of three
struct MikanMatrix4x3d
{
	double x0= 1;
	double x1= 0;
	double x2= 0;
	double x3= 0;
	double y0= 0;
	double y1= 1;
	double y2= 0;
	double y3= 0;
	double z0= 0;
	double z1= 0;
	double z2= 1;
	double z3= 0;
};

struct MikanTransform
{
	MikanVector3f scale;
	MikanQuatf rotation;
	MikanVector3f position;
};
