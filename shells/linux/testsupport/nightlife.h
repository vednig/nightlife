#ifndef NIGHTLIFE_H
#define NIGHTLIFE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Test-only fallback copy of the normative Bridge ABI v1.0 contract
 * from docs/BRIDGE.md. When bridge/include/nightlife.h is present, CMake
 * includes that authoritative header instead.
 */

#define NL_ABI_MAJOR 1u
#define NL_ABI_MINOR 4u
#define NL_ABI_VERSION ((NL_ABI_MAJOR << 16) | NL_ABI_MINOR)

enum {
  NL_OK = 0,
  NL_E_INVALID_HANDLE = 1,
  NL_E_INVALID_ARG = 2,
  NL_E_UTF8 = 3,
  NL_E_FORMAT = 4,
  NL_E_UNSUPPORTED = 5,
  NL_E_TXN_STATE = 6,
  NL_E_RANGE = 7,
  NL_E_VERSION = 8,
  NL_E_THREAD = 9,
  NL_E_TRAP = 10,
  NL_E_INTERNAL = 11
};

enum {
  NL_FORMAT_BOLD = 1u << 0,
  NL_FORMAT_ITALIC = 1u << 1,
  NL_FORMAT_UNDERLINE = 1u << 2
};

int32_t blood_last_trap_code(void);
const char *blood_last_trap_msg(void);
int32_t blood_thread_enter(void);
void blood_thread_leave(void);

static inline int32_t nl_check(int32_t status) {
  return blood_last_trap_code() != 0 ? NL_E_TRAP : status;
}

static inline const char *nl_status_text(int32_t status) {
  switch (status) {
    case NL_OK: return "";
    case NL_E_FORMAT: return "This file is damaged or is not a DOCX document, so it cannot be opened.";
    case NL_E_UNSUPPORTED: return "This kind of document is not supported.";
    case NL_E_UTF8: return "The text contains characters that cannot be read.";
    case NL_E_VERSION: return "Parts of the app do not fit together. Reinstall the app.";
    case NL_E_TXN_STATE: return "Another change is still in progress. Try again.";
    case NL_E_TRAP: return "Something went wrong in this document. Close it and open it again; changes since the last save may be lost.";
    case NL_E_INTERNAL: return "Something went wrong. Save your work under another name and restart the app.";
    default: return "That did not work. Try again.";
  }
}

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
int32_t nl_txn_insert_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset,
                           const uint8_t *text, size_t len);
int32_t nl_txn_delete_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset,
                           uint64_t byte_len);
int32_t nl_txn_set_format(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset,
                          uint64_t byte_len, uint32_t mask, uint32_t values);
int32_t nl_txn_commit(uint64_t ctx, uint64_t txn);
int32_t nl_txn_abort(uint64_t ctx, uint64_t txn);

int32_t nl_doc_undo(uint64_t ctx, uint64_t doc, uint32_t *out_did);
int32_t nl_doc_redo(uint64_t ctx, uint64_t doc, uint32_t *out_did);

#define NL_BOUNDARY_GRAPHEME 1u
#define NL_BOUNDARY_WORD 2u
#define NL_BOUNDARY_WORD_START 3u
#define NL_BOUNDARY_WORD_END 4u
#define NL_DIR_PREV 0u
#define NL_DIR_NEXT 1u

int32_t nl_doc_mark_saved(uint64_t ctx, uint64_t doc);
int32_t nl_doc_boundary(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t byte_offset,
                        uint32_t kind, uint32_t dir, uint64_t *out_byte_offset);
int32_t nl_doc_layout(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt, uint64_t *out_buf);
int32_t nl_doc_layout_range(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt,
                            uint64_t y_from, uint64_t y_to, uint64_t *out_buf);
int32_t nl_command_list(uint64_t ctx, uint64_t *out_buf);

#ifdef __cplusplus
}
#endif

#endif /* NIGHTLIFE_H */
