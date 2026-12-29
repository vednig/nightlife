/*
 * Transcription of docs/BRIDGE.md (contract v1.0) for building before
 * bridge/include/nightlife.h exists. The normative header is bridge/include/nightlife.h:
 * CMake uses it as soon as it is present, and refuses to build a release without it.
 */
#ifndef NIGHTLIFE_H
#define NIGHTLIFE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NL_OK 0
#define NL_E_INVALID_HANDLE 1
#define NL_E_INVALID_ARG 2
#define NL_E_UTF8 3
#define NL_E_FORMAT 4
#define NL_E_UNSUPPORTED 5
#define NL_E_TXN_STATE 6
#define NL_E_RANGE 7
#define NL_E_VERSION 8
#define NL_E_THREAD 9
#define NL_E_TRAP 10
#define NL_E_INTERNAL 11

uint32_t nl_abi_version(void);
int32_t nl_ctx_new(uint32_t client_major, uint32_t client_minor, uint64_t *out_ctx);
int32_t nl_ctx_free(uint64_t ctx);
int32_t nl_ctx_last_error(uint64_t ctx, uint64_t *out_buf);

int32_t nl_buf_len(uint64_t ctx, uint64_t buf, uint64_t *out_len);
int32_t nl_buf_copy(uint64_t ctx, uint64_t buf, uint8_t *dst, size_t dst_len);
int32_t nl_buf_free(uint64_t ctx, uint64_t buf);

int32_t nl_doc_new(uint64_t ctx, uint64_t *out_doc);
int32_t nl_doc_open_docx(uint64_t ctx, const uint8_t *bytes, size_t len, uint64_t *out_doc);
int32_t nl_doc_save_docx(uint64_t ctx, uint64_t doc, uint64_t *out_buf);
int32_t nl_doc_close(uint64_t ctx, uint64_t doc);

int32_t nl_doc_paragraph_count(uint64_t ctx, uint64_t doc, uint64_t *out_n);
int32_t nl_doc_paragraph_text(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t *out_buf);
int32_t nl_doc_fidelity_report(uint64_t ctx, uint64_t doc, uint64_t *out_buf);
int32_t nl_doc_is_dirty(uint64_t ctx, uint64_t doc, uint32_t *out_dirty);

int32_t nl_txn_begin(uint64_t ctx, uint64_t doc, uint64_t *out_txn);
int32_t nl_txn_insert_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, const uint8_t *text, size_t len);
int32_t nl_txn_delete_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, uint64_t byte_len);
int32_t nl_txn_set_format(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, uint64_t byte_len,
                          uint32_t mask, uint32_t values);
int32_t nl_txn_commit(uint64_t ctx, uint64_t txn);
int32_t nl_txn_abort(uint64_t ctx, uint64_t txn);

int32_t nl_doc_undo(uint64_t ctx, uint64_t doc, uint32_t *out_did);
int32_t nl_doc_redo(uint64_t ctx, uint64_t doc, uint32_t *out_did);

int32_t nl_doc_layout(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt, uint64_t *out_buf);
int32_t nl_command_list(uint64_t ctx, uint64_t *out_buf);

/* Blood embedding runtime (shape taken from `blood build --emit-header`). */
int32_t blood_thread_enter(void);
void blood_thread_leave(void);
int32_t blood_last_trap_code(void);
const char *blood_last_trap_msg(void);

#ifdef __cplusplus
}
#endif

#endif /* NIGHTLIFE_H */
