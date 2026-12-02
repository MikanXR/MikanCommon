#pragma once

// The standalone build links every set into one executable, so nothing is exported
#define MIKAN_MATH_FUNC(rval) rval
#define MIKAN_MATH_CLASS
