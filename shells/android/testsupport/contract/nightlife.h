/* Verbatim copy of bridge/include/nightlife.h v1.5 (core 38d9d61), for building the test double. */
/*
 * Nightlife core — C ABI v1.5. Normative header, maintained by hand; docs/BRIDGE.md is the contract.
 * bridge/tests/header_diff.sh checks these prototypes against the ones the Blood compiler emits.
 *
 * Rules that hold for every function
 *  - Returns an NL_* status, except nl_abi_version. Results come back through out-parameters.
 *  - Every out-parameter is set to 0 first and stays 0 on failure, a trap included. A NULL out-parameter is NL_E_INVALID_ARG.
 *  - Handles are opaque and never 0. Freed, foreign or made-up handles give NL_E_INVALID_HANDLE.
 *  - The caller owns every handle it receives. Freeing a context frees all its children.
 *  - A context belongs to the thread that created it; other threads get NL_E_THREAD, also once that
 *    thread has ended. So free it there first: afterwards nobody can.
 *  - If the core traps (a bug in the core), the function returns 0 and blood_last_trap_code() is not 0.
 *    Wrap every call in nl_check(). After a trap, and only then, the context is lost: its other calls
 *    return NL_E_TRAP too, and nl_ctx_free() still releases the handle.
 *  - Every other status, NL_E_INTERNAL included, leaves the context and its documents valid and as
 *    they were before the call.
 *
 * Text
 *  - UTF-8 in and out. Offsets are bytes in a paragraph's text.
 *  - Limits: a file of 256 MiB, 256 MiB unpacked, 64 MiB per part, and a memory budget of 320 MiB for
 *    everything an open document holds and needs to be saved. A file over a limit is NL_E_UNSUPPORTED,
 *    and so is an edit that would go over the budget; it changes nothing. What opened or was accepted can
 *    always be saved and opened again. About 16 MiB of plain text or 500000 short paragraphs fit.
 *  - A paragraph of any size opens, can be split and can be deleted from. Typing into it or formatting
 *    it is NL_E_UNSUPPORTED if it would then be longer than 3 MiB; docs/BRIDGE.md has the exact rule
 *    and examples. Undo keeps 100 steps, fewer when they hold more than 64 MiB.
 *  - A soft line break inside a paragraph is U+000B (one byte). '\n' never occurs in paragraph text.
 */
#ifndef NIGHTLIFE_H
#define NIGHTLIFE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NL_ABI_MAJOR 1
#define NL_ABI_MINOR 5

#define NL_OK 0
#define NL_E_INVALID_HANDLE 1
#define NL_E_INVALID_ARG 2
#define NL_E_UTF8 3
#define NL_E_FORMAT 4      /* unreadable or corrupt file */
#define NL_E_UNSUPPORTED 5 /* e.g. encrypted package, legacy binary, over a safety limit */
#define NL_E_TXN_STATE 6
#define NL_E_RANGE 7
#define NL_E_VERSION 8
#define NL_E_THREAD 9
#define NL_E_TRAP 10       /* the core trapped in this call, or in an earlier one on this context: free it */
#define NL_E_INTERNAL 11   /* e.g. a failed save, out of resources; the context and the document stay valid */

#define NL_FORMAT_BOLD 1u
#define NL_FORMAT_ITALIC 2u
#define NL_FORMAT_UNDERLINE 4u

#define NL_BOUNDARY_GRAPHEME 1u /* extended grapheme cluster (UAX #29) */
#define NL_BOUNDARY_WORD 2u     /* word start or end (UAX #29) */
#define NL_BOUNDARY_WORD_START 3u /* start of a word: of a UAX #29 segment with a letter or a digit */
#define NL_BOUNDARY_WORD_END 4u   /* end of such a word */
#define NL_DIR_PREV 0u
#define NL_DIR_NEXT 1u

/* ---- Version and context ---- */

/* (major << 16) | minor; v1.5 is 0x00010005. */
uint32_t nl_abi_version(void);
/* NL_E_VERSION if the major version differs or client_minor is newer than the core's. */
int32_t nl_ctx_new(uint32_t client_major, uint32_t client_minor, uint64_t *out_ctx);
/* Frees the context with its documents, buffers and transactions. */
int32_t nl_ctx_free(uint64_t ctx);
/* UTF-8 message of the last failing call on ctx; empty if none failed. Not cleared by success.
 * For NL_E_FORMAT, NL_E_UNSUPPORTED and NL_E_INTERNAL it is a sentence to show to the user. For the
 * others, which only a mistake in the shell causes, it is a note for its developer: show
 * nl_status_text() instead. After a trap there is none. */
int32_t nl_ctx_last_error(uint64_t ctx, uint64_t *out_buf);

/* ---- Buffers ---- */

int32_t nl_buf_len(uint64_t ctx, uint64_t buf, uint64_t *out_len);
/* dst_len must be at least the buffer length, else NL_E_RANGE and nothing is written. */
int32_t nl_buf_copy(uint64_t ctx, uint64_t buf, uint8_t *dst, size_t dst_len);
int32_t nl_buf_free(uint64_t ctx, uint64_t buf);

/* ---- Documents ---- */

/* One empty paragraph, Normal = Carlito 11 pt. */
int32_t nl_doc_new(uint64_t ctx, uint64_t *out_doc);
/* NL_E_FORMAT for damaged files, NL_E_UNSUPPORTED for encrypted, legacy or non-document files.
 * The bytes are copied; they need not outlive the call. */
int32_t nl_doc_open_docx(uint64_t ctx, const uint8_t *bytes, size_t len, uint64_t *out_doc);
/* Deterministic. Produces bytes only: the document stays dirty until nl_doc_mark_saved.
 * NL_E_TXN_STATE while a transaction is open. */
int32_t nl_doc_save_docx(uint64_t ctx, uint64_t doc, uint64_t *out_buf);
/* Call once the bytes of the most recent nl_doc_save_docx are safely stored. What was saved becomes the
 * clean state; edits made after that save keep the document dirty. NL_E_INVALID_ARG if the document
 * was never saved. */
int32_t nl_doc_mark_saved(uint64_t ctx, uint64_t doc);
/* Also discards the document's open transaction, if any. */
int32_t nl_doc_close(uint64_t ctx, uint64_t doc);

int32_t nl_doc_paragraph_count(uint64_t ctx, uint64_t doc, uint64_t *out_n);
/* Plain UTF-8. Tables, content controls and other blocks that are not modelled are not counted. */
int32_t nl_doc_paragraph_text(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t *out_buf);
/* JSON; schema in docs/BRIDGE.md. Reflects the edits made so far. */
int32_t nl_doc_fidelity_report(uint64_t ctx, uint64_t doc, uint64_t *out_buf);
/* 0 in the state last opened or marked as saved, also when undo or redo leads back to it; else 1.
 * States are compared, not text: typing a character and deleting it again leaves 1. */
int32_t nl_doc_is_dirty(uint64_t ctx, uint64_t doc, uint32_t *out_dirty);
/* The NL_BOUNDARY_* boundary before or after byte_offset in the paragraph; the offset itself at the
 * paragraph's start (NL_DIR_PREV) or end (NL_DIR_NEXT). An offset inside a cluster is fine, one inside
 * a UTF-8 character is NL_E_RANGE. NL_BOUNDARY_WORD stops at starts and ends of words, white space and
 * punctuation alike; NL_BOUNDARY_WORD_START and _END at words only, and at the paragraph's start or end
 * when there is no further word that way. */
int32_t nl_doc_boundary(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t byte_offset, uint32_t kind, uint32_t dir, uint64_t *out_byte_offset);

/* ---- Transactions: every mutation happens inside one ---- */

/* One per document at a time; a second begin is NL_E_TXN_STATE. */
int32_t nl_txn_begin(uint64_t ctx, uint64_t doc, uint64_t *out_txn);
/* byte_offset must be a character boundary, else NL_E_RANGE. '\n', "\r\n" and '\r' start a new
 * paragraph. Other control characters except tab and U+000B are NL_E_INVALID_ARG. */
int32_t nl_txn_insert_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, const uint8_t *text, size_t len);
/* A paragraph break counts as one byte, so deleting past the end joins with the next paragraph, and one
 * call deletes a selection over any number of paragraphs.
 * Images, fields and other anchors in the range are kept, as are tables between joined paragraphs. */
int32_t nl_txn_delete_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, uint64_t byte_len);
/* Sets the NL_FORMAT_* bits in mask to their value in values. The range stays in one paragraph. */
int32_t nl_txn_set_format(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, uint64_t byte_len, uint32_t mask, uint32_t values);
/* One undo step. A transaction that changed nothing adds no step and keeps the redo history.
 * NL_E_UNSUPPORTED: the result could not be saved correctly, so everything since nl_txn_begin is undone.
 * The transaction is closed then too: do not call nl_txn_abort. Show nl_ctx_last_error. */
int32_t nl_txn_commit(uint64_t ctx, uint64_t txn);
/* Restores the model exactly as it was at nl_txn_begin. */
int32_t nl_txn_abort(uint64_t ctx, uint64_t txn);

/* *out_did is 1 if a step was taken, 0 if there was none. NL_E_TXN_STATE during a transaction. */
int32_t nl_doc_undo(uint64_t ctx, uint64_t doc, uint32_t *out_did);
int32_t nl_doc_redo(uint64_t ctx, uint64_t doc, uint32_t *out_did);

/* ---- Layout and commands ---- */

/* Display list as JSON, docs/BRIDGE.md. width_milli_pt is the page width (36000..100000000), e.g.
 * 612000 for US Letter; 0 takes it from the document. Widths assume no kerning and no ligatures: draw with both turned off.
 * NL_E_UNSUPPORTED if the list is longer than 64 MiB; ask for a range then. */
int32_t nl_doc_layout(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt, uint64_t *out_buf);
/* The same, with only the lines and blocks that reach into [y_from, y_to) of the canvas, plus "total_h"
 * and "rev". Use this one to draw: the core keeps the layout, so after an edit only the paragraphs it
 * touched are broken into lines again. Asking for another width in between throws that away.
 * NL_E_INVALID_ARG if y_from > y_to; nothing is an error about a range past the end. */
int32_t nl_doc_layout_range(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt, uint64_t y_from, uint64_t y_to, uint64_t *out_buf);
/* The shared command and shortcut registry, JSON. */
int32_t nl_command_list(uint64_t ctx, uint64_t *out_buf);

/* ---- Blood runtime (provided by the same library) ---- */

/* Call on a thread the core did not create before its first nl_* call, and leave before it exits. */
extern int32_t blood_thread_enter(void);
extern void blood_thread_leave(void);
/* Trap code of this thread's last call into the library; 0 if it did not trap. */
extern int32_t blood_last_trap_code(void);
extern const char *blood_last_trap_msg(void);

/* Status of a call including traps: int32_t st = nl_check(nl_doc_new(ctx, &doc)); */
static inline int32_t nl_check(int32_t status) {
    return blood_last_trap_code() != 0 ? NL_E_TRAP : status;
}

/* What to tell the user about a status when nl_ctx_last_error() has nothing better. English, G1. */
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

#ifdef __cplusplus
}
#endif

#endif /* NIGHTLIFE_H */
