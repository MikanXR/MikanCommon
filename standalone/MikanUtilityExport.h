#pragma once

// The standalone build compiles the Utility set into an executable, so the
// export macros a consuming application supplies collapse to nothing here.
// MIKAN_UTILITY_FUNC is used function-style: MIKAN_UTILITY_FUNC(bool) foo();
#define MIKAN_UTILITY_CLASS
#define MIKAN_UTILITY_FUNC(rval) rval
