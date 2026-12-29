#ifndef NL_BRIDGE_H
#define NL_BRIDGE_H

#include <glib.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nightlife.h"
#include "nl_json.h"

#define NL_BRIDGE_ERROR (nl_bridge_error_quark())
GQuark nl_bridge_error_quark(void);

typedef struct {
  uint64_t ctx;
  uint32_t abi_major;
  uint32_t abi_minor;
  bool initialized;
  bool thread_entered;
  bool trapped;
} NlBridge;

bool nl_bridge_init(NlBridge *b, GError **error);
void nl_bridge_shutdown(NlBridge *b);
bool nl_bridge_has_v11(const NlBridge *b);
bool nl_bridge_has_v12(const NlBridge *b);

/* Checked bridge call helper: wraps nightlife.h nl_check() and nl_ctx_last_error(). */
int32_t nl_bridge_check(NlBridge *b, int32_t status, const char *op, GError **error);

bool nl_bridge_doc_new(NlBridge *b, uint64_t *out_doc, GError **error);
bool nl_bridge_doc_open_docx(NlBridge *b, const uint8_t *bytes, size_t len, uint64_t *out_doc, GError **error);
bool nl_bridge_doc_save_docx(NlBridge *b, uint64_t doc, GBytes **out_bytes, GError **error);
bool nl_bridge_doc_close(NlBridge *b, uint64_t doc, GError **error);

bool nl_bridge_doc_paragraph_count(NlBridge *b, uint64_t doc, uint64_t *out_count, GError **error);
bool nl_bridge_doc_paragraph_text(NlBridge *b, uint64_t doc, uint64_t para, char **out_utf8, GError **error);
bool nl_bridge_doc_is_dirty(NlBridge *b, uint64_t doc, bool *out_dirty, GError **error);

bool nl_bridge_doc_fidelity_report(NlBridge *b, uint64_t doc, NlFidelityReport *out_rep, GError **error);
bool nl_bridge_doc_layout(NlBridge *b, uint64_t doc, uint32_t width_milli_pt, NlDisplayList *out_dl, GError **error);
bool nl_bridge_doc_layout_range(NlBridge *b, uint64_t doc, uint32_t width_milli_pt,
                                uint64_t y_from, uint64_t y_to, NlDisplayList *out_dl, GError **error);
bool nl_bridge_command_list(NlBridge *b, NlCommandList *out_cmds, GError **error);

bool nl_bridge_txn_begin(NlBridge *b, uint64_t doc, uint64_t *out_txn, GError **error);
bool nl_bridge_txn_insert_text(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                               const char *utf8, size_t len, GError **error);
bool nl_bridge_txn_delete_text(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                               uint64_t byte_len, GError **error);
bool nl_bridge_txn_set_format(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                              uint64_t byte_len, uint32_t mask, uint32_t values, GError **error);
bool nl_bridge_txn_commit(NlBridge *b, uint64_t txn, GError **error);
bool nl_bridge_txn_abort(NlBridge *b, uint64_t txn, GError **error);

#ifndef NL_BOUNDARY_GRAPHEME
#define NL_BOUNDARY_GRAPHEME 1
#define NL_BOUNDARY_WORD 2
#define NL_DIR_PREV 0
#define NL_DIR_NEXT 1
#endif

bool nl_bridge_doc_mark_saved(NlBridge *b, uint64_t doc, GError **error);
bool nl_bridge_doc_boundary(NlBridge *b, uint64_t doc, uint64_t para, uint64_t byte_offset,
                            uint32_t kind, uint32_t dir, uint64_t *out_byte_offset, GError **error);

bool nl_bridge_doc_undo(NlBridge *b, uint64_t doc, bool *out_did, GError **error);
bool nl_bridge_doc_redo(NlBridge *b, uint64_t doc, bool *out_did, GError **error);

#endif /* NL_BRIDGE_H */
