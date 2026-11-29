#pragma once

// The standalone build compiles the CoreApp set into an executable, so the
// export macros a consuming application supplies collapse to nothing here.
// MIKAN_COREAPP_FUNC is used function-style: MIKAN_COREAPP_FUNC(void) foo();
#define MIKAN_COREAPP_CLASS
#define MIKAN_COREAPP_FUNC(rval) rval
