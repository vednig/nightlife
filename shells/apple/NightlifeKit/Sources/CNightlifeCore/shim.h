#ifndef NIGHTLIFE_APPLE_SHIM_H
#define NIGHTLIFE_APPLE_SHIM_H

/* The normative header is bridge/include/nightlife.h, owned by bridge-abi; failing that, the copy
   scripts/use-core.sh takes along with a core built elsewhere. */
#if __has_include("../../../../../bridge/include/nightlife.h")
#include "../../../../../bridge/include/nightlife.h"
#elif __has_include("../../../build/core/include/nightlife.h")
#include "../../../build/core/include/nightlife.h"
#else
#error "nightlife.h not found: run scripts/use-core.sh BRIDGE_DIR first"
#endif

#endif
