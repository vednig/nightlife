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

/* Contract v1.1 additions, transcribed from docs/BRIDGE.md, for headers that still describe v1.0. */
#ifndef NL_BOUNDARY_GRAPHEME
#define NL_BOUNDARY_GRAPHEME 1
#define NL_BOUNDARY_WORD 2
#define NL_DIR_PREV 0
#define NL_DIR_NEXT 1
#ifdef __cplusplus
extern "C" {
#endif
int32_t nl_doc_mark_saved(uint64_t ctx, uint64_t doc);
int32_t nl_doc_boundary(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t byte_offset,
                        uint32_t kind, uint32_t dir, uint64_t *out_byte_offset);
#ifdef __cplusplus
}
#endif
#endif

/* Contract v1.2. Weak, so that a v1.1 core still links (with -U in the linker flags); only call it when
   nl_abi_version() says 1.2 or later. */
#ifdef __cplusplus
extern "C" {
#endif
int32_t nl_doc_layout_range(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt,
                            uint64_t y_from, uint64_t y_to, uint64_t *out_buf) __attribute__((weak_import));
#ifdef __cplusplus
}
#endif

#endif
