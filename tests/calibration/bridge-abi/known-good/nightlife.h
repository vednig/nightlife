#ifndef NIGHTLIFE_H
#define NIGHTLIFE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint64_t nl_doc;
int32_t nl_doc_close(uint64_t ctx, uint64_t doc);
int32_t nl_txn_abort(uint64_t ctx, uint64_t txn);

#ifdef __cplusplus
}
#endif

#endif /* NIGHTLIFE_H */
