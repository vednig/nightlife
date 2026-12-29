#include "nl_bridge.h"

#include <stdlib.h>
#include <string.h>

GQuark nl_bridge_error_quark(void) {
  return g_quark_from_static_string("nl-bridge-error-quark");
}

static const char *status_name(int32_t s) {
  switch (s) {
    case NL_OK: return "NL_OK";
    case NL_E_INVALID_HANDLE: return "NL_E_INVALID_HANDLE";
    case NL_E_INVALID_ARG: return "NL_E_INVALID_ARG";
    case NL_E_UTF8: return "NL_E_UTF8";
    case NL_E_FORMAT: return "NL_E_FORMAT";
    case NL_E_UNSUPPORTED: return "NL_E_UNSUPPORTED";
    case NL_E_TXN_STATE: return "NL_E_TXN_STATE";
    case NL_E_RANGE: return "NL_E_RANGE";
    case NL_E_VERSION: return "NL_E_VERSION";
    case NL_E_THREAD: return "NL_E_THREAD";
    case NL_E_TRAP: return "NL_E_TRAP";
    case NL_E_INTERNAL: return "NL_E_INTERNAL";
    default: return "NL_E_UNKNOWN";
  }
}

/*
 * Short-circuits before evaluating any C core call expression once b->trapped is
 * latched (except nl_ctx_free(), which releases the trapped context handle).
 */
#define NL_CALL_CHECKED(b, op_name, call_expr, error)                          \
  (((b) && (b)->trapped && strcmp((op_name), "nl_ctx_free") != 0)              \
       ? nl_bridge_check((b), NL_E_INTERNAL, (op_name), (error))               \
       : nl_bridge_check((b), (call_expr), (op_name), (error)))

static bool status_has_user_detail(int32_t s) {
  return s == NL_E_FORMAT || s == NL_E_UNSUPPORTED || s == NL_E_INTERNAL;
}

static int32_t check_no_detail(NlBridge *b, int32_t status, const char *op, GError **out_err) {
  int32_t checked = nl_check(status);
  if (checked == NL_E_TRAP) {
    int32_t trap = blood_last_trap_code();
    const char *tmsg = blood_last_trap_msg();
    if (b) b->trapped = true;
    g_warning("%s trapped in Blood core (code %d): %s",
              op ? op : "bridge call", trap, tmsg ? tmsg : "unknown trap");
    g_set_error(out_err, NL_BRIDGE_ERROR, NL_E_TRAP, "%s", nl_status_text(NL_E_TRAP));
    return NL_E_TRAP;
  }
  if (checked != NL_OK) {
    g_set_error(out_err, NL_BRIDGE_ERROR, checked, "%s", nl_status_text(checked));
  }
  return checked;
}

static bool checked_buf_free_no_detail(NlBridge *b, uint64_t buf, GError **out_err) {
  if (!b || buf == 0 || b->ctx == 0) return true;
  if (b->trapped) return false;
  return check_no_detail(b, nl_buf_free(b->ctx, buf), "nl_buf_free", out_err) == NL_OK;
}

static bool checked_buf_free(NlBridge *b, uint64_t buf, GError **error) {
  if (!b || buf == 0 || b->ctx == 0) return true;
  if (b->trapped) return false;
  return nl_bridge_check(b, nl_buf_free(b->ctx, buf), "nl_buf_free", error) == NL_OK;
}

static void cleanup_buf_on_error(NlBridge *b, uint64_t buf, GError **primary_error) {
  if (!b || buf == 0 || b->ctx == 0 || b->trapped) return;
  GError *free_err = NULL;
  if (!checked_buf_free(b, buf, &free_err)) {
    if (free_err && free_err->code == NL_E_TRAP && primary_error) {
      g_clear_error(primary_error);
      g_propagate_error(primary_error, free_err);
      free_err = NULL;
    }
    g_clear_error(&free_err);
  }
}

static char *read_buf_utf8_checked(NlBridge *b, uint64_t buf, size_t *out_len, GError **out_err) {
  if (!b || b->trapped || b->ctx == 0 || buf == 0) return NULL;
  uint64_t len = 0;
  int32_t st = check_no_detail(b, nl_buf_len(b->ctx, buf, &len), "nl_buf_len", out_err);
  if (st != NL_OK) {
    if (!b->trapped) checked_buf_free_no_detail(b, buf, b->trapped ? NULL : out_err);
    return NULL;
  }
  char *dst = g_malloc((gsize)len + 1);
  if (len > 0) {
    st = check_no_detail(b, nl_buf_copy(b->ctx, buf, (uint8_t *)dst, (size_t)len), "nl_buf_copy", out_err);
    if (st != NL_OK) {
      g_free(dst);
      if (!b->trapped) checked_buf_free_no_detail(b, buf, NULL);
      return NULL;
    }
  }
  dst[len] = '\0';
  if (!checked_buf_free_no_detail(b, buf, out_err)) {
    g_free(dst);
    return NULL;
  }
  if (out_len) *out_len = (size_t)len;
  return dst;
}

int32_t nl_bridge_check(NlBridge *b, int32_t status, const char *op, GError **error) {
  if (b && b->trapped && strcmp(op ? op : "", "nl_ctx_free") != 0) {
    g_debug("%s aborted: core context was lost due to an earlier trap",
            op ? op : "bridge call");
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL, "%s", nl_status_text(NL_E_INTERNAL));
    return NL_E_INTERNAL;
  }
  int32_t checked = nl_check(status);
  if (checked == NL_E_TRAP) {
    int32_t trap = blood_last_trap_code();
    const char *tmsg = blood_last_trap_msg();
    if (b) b->trapped = true;
    g_warning("%s trapped in Blood core (code %d): %s",
              op ? op : "bridge call", trap, tmsg ? tmsg : "unknown trap");
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_TRAP, "%s", nl_status_text(NL_E_TRAP));
    return NL_E_TRAP;
  }
  if (checked == NL_OK) return NL_OK;

  char *detail = NULL;
  GError *detail_err = NULL;
  if (b && b->ctx != 0 && !b->trapped) {
    uint64_t err_buf = 0;
    int32_t est = check_no_detail(b, nl_ctx_last_error(b->ctx, &err_buf),
                                  "nl_ctx_last_error", &detail_err);
    if (est == NL_E_TRAP) {
      g_clear_error(error);
      g_propagate_error(error, detail_err);
      return NL_E_TRAP;
    }
    if (est == NL_OK && err_buf != 0) {
      g_clear_error(&detail_err);
      detail = read_buf_utf8_checked(b, err_buf, NULL, &detail_err);
      if (b->trapped || (detail_err && detail_err->code == NL_E_TRAP)) {
        g_free(detail);
        g_clear_error(error);
        if (detail_err) {
          g_propagate_error(error, detail_err);
        } else {
          g_set_error(error, NL_BRIDGE_ERROR, NL_E_TRAP, "%s", nl_status_text(NL_E_TRAP));
        }
        return NL_E_TRAP;
      }
      g_clear_error(&detail_err);
    } else {
      g_clear_error(&detail_err);
    }
  }

  /* Per nightlife.h: NL_E_FORMAT, NL_E_UNSUPPORTED, NL_E_INTERNAL return user sentences in nl_ctx_last_error();
   * other statuses have developer notes in nl_ctx_last_error() and should present nl_status_text() to the user. */
  const char *user_msg = nl_status_text(checked);
  if (status_has_user_detail(checked) && detail && *detail) {
    user_msg = detail;
  } else if (detail && *detail) {
    g_debug("%s (%s): %s", op ? op : "bridge call", status_name(checked), detail);
  }
  g_set_error(error, NL_BRIDGE_ERROR, checked, "%s", user_msg);
  g_free(detail);
  return checked;
}

static bool take_buf_bytes(NlBridge *b, uint64_t buf, GBytes **out_bytes, GError **error) {
  uint64_t len = 0;
  if (NL_CALL_CHECKED(b, "nl_buf_len", nl_buf_len(b->ctx, buf, &len), error) != NL_OK) {
    cleanup_buf_on_error(b, buf, error);
    return false;
  }
  uint8_t *raw = g_malloc((gsize)(len > 0 ? len : 1));
  if (len > 0) {
    if (NL_CALL_CHECKED(b, "nl_buf_copy", nl_buf_copy(b->ctx, buf, raw, (size_t)len), error) != NL_OK) {
      g_free(raw);
      cleanup_buf_on_error(b, buf, error);
      return false;
    }
  }
  if (!checked_buf_free(b, buf, error)) {
    g_free(raw);
    return false;
  }
  *out_bytes = g_bytes_new_take(raw, (gsize)len);
  return true;
}

static bool take_buf_utf8(NlBridge *b, uint64_t buf, char **out_utf8, size_t *out_len, GError **error) {
  uint64_t len = 0;
  if (NL_CALL_CHECKED(b, "nl_buf_len", nl_buf_len(b->ctx, buf, &len), error) != NL_OK) {
    cleanup_buf_on_error(b, buf, error);
    return false;
  }
  char *s = g_malloc((gsize)len + 1);
  if (len > 0) {
    if (NL_CALL_CHECKED(b, "nl_buf_copy", nl_buf_copy(b->ctx, buf, (uint8_t *)s, (size_t)len), error) != NL_OK) {
      g_free(s);
      cleanup_buf_on_error(b, buf, error);
      return false;
    }
  }
  s[len] = '\0';
  if (!checked_buf_free(b, buf, error)) {
    g_free(s);
    return false;
  }
  *out_utf8 = s;
  if (out_len) *out_len = (size_t)len;
  return true;
}

bool nl_bridge_init(NlBridge *b, GError **error) {
  memset(b, 0, sizeof(*b));
  blood_thread_enter();
  b->thread_entered = true;

  uint32_t ver = nl_abi_version();
  if (blood_last_trap_code() != 0) {
    nl_bridge_check(b, NL_E_TRAP, "nl_abi_version", error);
    return false;
  }
  uint32_t major = ver >> 16;
  uint32_t minor = ver & 0xFFFFu;
  if (major != NL_ABI_MAJOR || minor < 1u) {
    g_debug("Incompatible bridge ABI version %u.%u (client requires %u.1+)",
            major, minor, NL_ABI_MAJOR);
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_VERSION, "%s", nl_status_text(NL_E_VERSION));
    return false;
  }
  b->abi_major = major;
  b->abi_minor = minor;

  uint32_t req_minor = MIN((uint32_t)NL_ABI_MINOR, minor);
  uint64_t ctx = 0;
  if (nl_bridge_check(b, nl_ctx_new(NL_ABI_MAJOR, req_minor, &ctx), "nl_ctx_new", error) != NL_OK) {
    return false;
  }
  b->ctx = ctx;
  b->initialized = true;
  return true;
}

bool nl_bridge_has_v11(const NlBridge *b) {
  return b && b->initialized && b->abi_minor >= 1;
}

bool nl_bridge_has_v12(const NlBridge *b) {
  return b && b->initialized && b->abi_minor >= 2;
}

void nl_bridge_shutdown(NlBridge *b) {
  if (!b) return;
  if (b->ctx != 0) {
    nl_bridge_check(b, nl_ctx_free(b->ctx), "nl_ctx_free", NULL);
    b->ctx = 0;
  }
  b->initialized = false;
  if (b->thread_entered) {
    blood_thread_leave();
    b->thread_entered = false;
  }
}

bool nl_bridge_doc_new(NlBridge *b, uint64_t *out_doc, GError **error) {
  return NL_CALL_CHECKED(b, "nl_doc_new", nl_doc_new(b->ctx, out_doc), error) == NL_OK;
}

bool nl_bridge_doc_open_docx(NlBridge *b, const uint8_t *bytes, size_t len, uint64_t *out_doc, GError **error) {
  return NL_CALL_CHECKED(b, "nl_doc_open_docx", nl_doc_open_docx(b->ctx, bytes, len, out_doc), error) == NL_OK;
}

bool nl_bridge_doc_save_docx(NlBridge *b, uint64_t doc, GBytes **out_bytes, GError **error) {
  uint64_t buf = 0;
  if (NL_CALL_CHECKED(b, "nl_doc_save_docx", nl_doc_save_docx(b->ctx, doc, &buf), error) != NL_OK) {
    return false;
  }
  return take_buf_bytes(b, buf, out_bytes, error);
}

bool nl_bridge_doc_close(NlBridge *b, uint64_t doc, GError **error) {
  return NL_CALL_CHECKED(b, "nl_doc_close", nl_doc_close(b->ctx, doc), error) == NL_OK;
}

bool nl_bridge_doc_paragraph_count(NlBridge *b, uint64_t doc, uint64_t *out_count, GError **error) {
  return NL_CALL_CHECKED(b, "nl_doc_paragraph_count", nl_doc_paragraph_count(b->ctx, doc, out_count), error) == NL_OK;
}

bool nl_bridge_doc_paragraph_text(NlBridge *b, uint64_t doc, uint64_t para, char **out_utf8, GError **error) {
  uint64_t buf = 0;
  if (NL_CALL_CHECKED(b, "nl_doc_paragraph_text", nl_doc_paragraph_text(b->ctx, doc, para, &buf), error) != NL_OK) {
    return false;
  }
  return take_buf_utf8(b, buf, out_utf8, NULL, error);
}

bool nl_bridge_doc_is_dirty(NlBridge *b, uint64_t doc, bool *out_dirty, GError **error) {
  uint32_t d = 0;
  if (NL_CALL_CHECKED(b, "nl_doc_is_dirty", nl_doc_is_dirty(b->ctx, doc, &d), error) != NL_OK) {
    return false;
  }
  *out_dirty = (d != 0);
  return true;
}

bool nl_bridge_doc_fidelity_report(NlBridge *b, uint64_t doc, NlFidelityReport *out_rep, GError **error) {
  uint64_t buf = 0;
  if (NL_CALL_CHECKED(b, "nl_doc_fidelity_report", nl_doc_fidelity_report(b->ctx, doc, &buf), error) != NL_OK) {
    return false;
  }
  char *json = NULL;
  size_t len = 0;
  if (!take_buf_utf8(b, buf, &json, &len, error)) return false;
  char *jerr = NULL;
  bool ok = nl_parse_fidelity_report(json, len, out_rep, &jerr);
  g_free(json);
  if (!ok) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL,
                "Invalid fidelity report JSON: %s", jerr ? jerr : "parse error");
    free(jerr);
  }
  return ok;
}

bool nl_bridge_doc_layout(NlBridge *b, uint64_t doc, uint32_t width_milli_pt, NlDisplayList *out_dl, GError **error) {
  uint64_t buf = 0;
  if (NL_CALL_CHECKED(b, "nl_doc_layout", nl_doc_layout(b->ctx, doc, width_milli_pt, &buf), error) != NL_OK) {
    return false;
  }
  char *json = NULL;
  size_t len = 0;
  if (!take_buf_utf8(b, buf, &json, &len, error)) return false;
  char *jerr = NULL;
  bool ok = nl_parse_display_list(json, len, out_dl, &jerr);
  g_free(json);
  if (!ok) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL,
                "Invalid display list JSON: %s", jerr ? jerr : "parse error");
    free(jerr);
  }
  return ok;
}

bool nl_bridge_doc_layout_range(NlBridge *b, uint64_t doc, uint32_t width_milli_pt,
                                uint64_t y_from, uint64_t y_to, NlDisplayList *out_dl, GError **error) {
#if defined(NL_ABI_MINOR) && NL_ABI_MINOR >= 2
  if (nl_bridge_has_v12(b)) {
    uint64_t buf = 0;
    if (NL_CALL_CHECKED(b, "nl_doc_layout_range",
                        nl_doc_layout_range(b->ctx, doc, width_milli_pt, y_from, y_to, &buf),
                        error) != NL_OK) {
      return false;
    }
    char *json = NULL;
    size_t len = 0;
    if (!take_buf_utf8(b, buf, &json, &len, error)) return false;
    char *jerr = NULL;
    bool ok = nl_parse_display_list(json, len, out_dl, &jerr);
    g_free(json);
    if (!ok) {
      g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL,
                  "Invalid layout_range JSON: %s", jerr ? jerr : "parse error");
      free(jerr);
    }
    return ok;
  }
#else
  (void)y_from;
  (void)y_to;
#endif
  return nl_bridge_doc_layout(b, doc, width_milli_pt, out_dl, error);
}

bool nl_bridge_command_list(NlBridge *b, NlCommandList *out_cmds, GError **error) {
  uint64_t buf = 0;
  if (NL_CALL_CHECKED(b, "nl_command_list", nl_command_list(b->ctx, &buf), error) != NL_OK) {
    return false;
  }
  char *json = NULL;
  size_t len = 0;
  if (!take_buf_utf8(b, buf, &json, &len, error)) return false;
  char *jerr = NULL;
  bool ok = nl_parse_command_list(json, len, out_cmds, &jerr);
  g_free(json);
  if (!ok) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL,
                "Invalid command list JSON: %s", jerr ? jerr : "parse error");
    free(jerr);
  }
  return ok;
}

bool nl_bridge_txn_begin(NlBridge *b, uint64_t doc, uint64_t *out_txn, GError **error) {
  return NL_CALL_CHECKED(b, "nl_txn_begin", nl_txn_begin(b->ctx, doc, out_txn), error) == NL_OK;
}

bool nl_bridge_txn_insert_text(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                               const char *utf8, size_t len, GError **error) {
  return NL_CALL_CHECKED(b, "nl_txn_insert_text",
                         nl_txn_insert_text(b->ctx, txn, para, byte_offset, (const uint8_t *)utf8, len),
                         error) == NL_OK;
}

bool nl_bridge_txn_delete_text(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                               uint64_t byte_len, GError **error) {
  return NL_CALL_CHECKED(b, "nl_txn_delete_text",
                         nl_txn_delete_text(b->ctx, txn, para, byte_offset, byte_len),
                         error) == NL_OK;
}

bool nl_bridge_txn_set_format(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                              uint64_t byte_len, uint32_t mask, uint32_t values, GError **error) {
  return NL_CALL_CHECKED(b, "nl_txn_set_format",
                         nl_txn_set_format(b->ctx, txn, para, byte_offset, byte_len, mask, values),
                         error) == NL_OK;
}

bool nl_bridge_txn_commit(NlBridge *b, uint64_t txn, GError **error) {
  return NL_CALL_CHECKED(b, "nl_txn_commit", nl_txn_commit(b->ctx, txn), error) == NL_OK;
}

bool nl_bridge_txn_abort(NlBridge *b, uint64_t txn, GError **error) {
  return NL_CALL_CHECKED(b, "nl_txn_abort", nl_txn_abort(b->ctx, txn), error) == NL_OK;
}

bool nl_bridge_doc_mark_saved(NlBridge *b, uint64_t doc, GError **error) {
  if (!b || !b->initialized || doc == 0) return false;
  if (b->trapped) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL, "%s", nl_status_text(NL_E_INTERNAL));
    return false;
  }
  if (!nl_bridge_has_v11(b)) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_VERSION, "%s", nl_status_text(NL_E_VERSION));
    return false;
  }
  return NL_CALL_CHECKED(b, "nl_doc_mark_saved", nl_doc_mark_saved(b->ctx, doc), error) == NL_OK;
}

bool nl_bridge_doc_boundary(NlBridge *b, uint64_t doc, uint64_t para, uint64_t byte_offset,
                            uint32_t kind, uint32_t dir, uint64_t *out_byte_offset, GError **error) {
  if (!b || !b->initialized || doc == 0 || !out_byte_offset) return false;
  if (b->trapped) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL, "%s", nl_status_text(NL_E_INTERNAL));
    return false;
  }
  if (!nl_bridge_has_v11(b)) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_VERSION, "%s", nl_status_text(NL_E_VERSION));
    return false;
  }
  return NL_CALL_CHECKED(
             b, "nl_doc_boundary",
             nl_doc_boundary(b->ctx, doc, para, byte_offset, kind, dir, out_byte_offset),
             error) == NL_OK;
}

bool nl_bridge_doc_undo(NlBridge *b, uint64_t doc, bool *out_did, GError **error) {
  uint32_t did = 0;
  if (NL_CALL_CHECKED(b, "nl_doc_undo", nl_doc_undo(b->ctx, doc, &did), error) != NL_OK) {
    return false;
  }
  *out_did = (did != 0);
  return true;
}

bool nl_bridge_doc_redo(NlBridge *b, uint64_t doc, bool *out_did, GError **error) {
  uint32_t did = 0;
  if (NL_CALL_CHECKED(b, "nl_doc_redo", nl_doc_redo(b->ctx, doc, &did), error) != NL_OK) {
    return false;
  }
  *out_did = (did != 0);
  return true;
}
