#ifndef NIGHTLIFE_APPLE_SHIM_H
#define NIGHTLIFE_APPLE_SHIM_H

/* The normative header is bridge/include/nightlife.h, owned by bridge-abi. It wins whenever it
   is present, then the copy scripts/use-core.sh takes along with a core built elsewhere.
   nightlife_contract_v1.h is a transcription of docs/BRIDGE.md for building without either. */
#if __has_include("../../../../../bridge/include/nightlife.h")
#include "../../../../../bridge/include/nightlife.h"
#define NL_APPLE_NORMATIVE_HEADER 1
#elif __has_include("../../../build/core/include/nightlife.h")
#include "../../../build/core/include/nightlife.h"
#define NL_APPLE_NORMATIVE_HEADER 1
#else
#include "nightlife_contract_v1.h"
#define NL_APPLE_NORMATIVE_HEADER 0
#endif

#endif
