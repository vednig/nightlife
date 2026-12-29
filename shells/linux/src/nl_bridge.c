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

static char *read_buf_utf8_raw(uint64_t ctx, uint64_t buf, size_t *out_len) {
  uint64_t len = 0;
  int32_t st = nl_buf_len(ctx, buf, &len);
  if (blood_last_trap_code() != 0 || st != NL_OK) {
    nl_buf_free(ctx, buf);
    return NULL;
  }
  char *dst = g_malloc((gsize)len + 1);
  if (len > 0) {
    st = nl_buf_copy(ctx, buf, (uint8_t *)dst, (size_t)len);
    if (blood_last_trap_code() != 0 || st != NL_OK) {
      g_free(dst);
      nl_buf_free(ctx, buf);
      return NULL;
    }
  }
  dst[len] = '\0';
  nl_buf_free(ctx, buf);
  if (out_len) *out_len = (size_t)len;
  return dst;
}

int32_t nl_bridge_check(NlBridge *b, int32_t status, const char *op, GError **error) {
  if (b && b->trapped && strcmp(op ? op : "", "nl_ctx_free") != 0) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL,
                "%s aborted: core context was lost due to an earlier trap",
                op ? op : "bridge call");
    return NL_E_INTERNAL;
  }
  int32_t checked = nl_check(status);
  if (checked == NL_E_TRAP) {
    int32_t trap = blood_last_trap_code();
    const char *tmsg = blood_last_trap_msg();
    if (b) b->trapped = true;
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_TRAP,
                "%s trapped in Blood core (code %d): %s",
                op ? op : "bridge call", trap, tmsg ? tmsg : "unknown trap");
    return NL_E_TRAP;
  }
  if (checked == NL_OK) return NL_OK;

  char *detail = NULL;
  if (b && b->ctx != 0 && !b->trapped) {
    uint64_t err_buf = 0;
    int32_t est = nl_check(nl_ctx_last_error(b->ctx, &err_buf));
    if (est == NL_OK && err_buf != 0) {
      detail = read_buf_utf8_raw(b->ctx, err_buf, NULL);
    }
  }

  g_set_error(error, NL_BRIDGE_ERROR, checked,
              "%s failed (%s): %s",
              op ? op : "bridge call",
              status_name(checked),
              (detail && *detail) ? detail : status_name(checked));
  g_free(detail);
  return checked;
}

static bool take_buf_bytes(NlBridge *b, uint64_t buf, GBytes **out_bytes, GError **error) {
  uint64_t len = 0;
  if (nl_bridge_check(b, nl_buf_len(b->ctx, buf, &len), "nl_buf_len", error) != NL_OK) {
    nl_buf_free(b->ctx, buf);
    return false;
  }
  uint8_t *raw = g_malloc((gsize)(len > 0 ? len : 1));
  if (len > 0) {
    if (nl_bridge_check(b, nl_buf_copy(b->ctx, buf, raw, (size_t)len), "nl_buf_copy", error) != NL_OK) {
      g_free(raw);
      nl_buf_free(b->ctx, buf);
      return false;
    }
  }
  nl_bridge_check(b, nl_buf_free(b->ctx, buf), "nl_buf_free", NULL);
  *out_bytes = g_bytes_new_take(raw, (gsize)len);
  return true;
}

static bool take_buf_utf8(NlBridge *b, uint64_t buf, char **out_utf8, size_t *out_len, GError **error) {
  uint64_t len = 0;
  if (nl_bridge_check(b, nl_buf_len(b->ctx, buf, &len), "nl_buf_len", error) != NL_OK) {
    nl_buf_free(b->ctx, buf);
    return false;
  }
  char *s = g_malloc((gsize)len + 1);
  if (len > 0) {
    if (nl_bridge_check(b, nl_buf_copy(b->ctx, buf, (uint8_t *)s, (size_t)len), "nl_buf_copy", error) != NL_OK) {
      g_free(s);
      nl_buf_free(b->ctx, buf);
      return false;
    }
  }
  s[len] = '\0';
  nl_bridge_check(b, nl_buf_free(b->ctx, buf), "nl_buf_free", NULL);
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
  if (major != NL_ABI_MAJOR || NL_ABI_MINOR > minor) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_VERSION,
                "Incompatible bridge ABI version %u.%u (client %u.%u)",
                major, minor, NL_ABI_MAJOR, NL_ABI_MINOR);
    return false;
  }
  uint64_t ctx = 0;
  if (nl_bridge_check(b, nl_ctx_new(NL_ABI_MAJOR, NL_ABI_MINOR, &ctx), "nl_ctx_new", error) != NL_OK) {
    return false;
  }
  b->ctx = ctx;
  b->initialized = true;
  return true;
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
  return nl_bridge_check(b, nl_doc_new(b->ctx, out_doc), "nl_doc_new", error) == NL_OK;
}

bool nl_bridge_doc_open_docx(NlBridge *b, const uint8_t *bytes, size_t len, uint64_t *out_doc, GError **error) {
  return nl_bridge_check(b, nl_doc_open_docx(b->ctx, bytes, len, out_doc), "nl_doc_open_docx", error) == NL_OK;
}

bool nl_bridge_doc_save_docx(NlBridge *b, uint64_t doc, GBytes **out_bytes, GError **error) {
  uint64_t buf = 0;
  if (nl_bridge_check(b, nl_doc_save_docx(b->ctx, doc, &buf), "nl_doc_save_docx", error) != NL_OK) {
    return false;
  }
  return take_buf_bytes(b, buf, out_bytes, error);
}

bool nl_bridge_doc_close(NlBridge *b, uint64_t doc, GError **error) {
  return nl_bridge_check(b, nl_doc_close(b->ctx, doc), "nl_doc_close", error) == NL_OK;
}

bool nl_bridge_doc_paragraph_count(NlBridge *b, uint64_t doc, uint64_t *out_count, GError **error) {
  return nl_bridge_check(b, nl_doc_paragraph_count(b->ctx, doc, out_count), "nl_doc_paragraph_count", error) == NL_OK;
}

bool nl_bridge_doc_paragraph_text(NlBridge *b, uint64_t doc, uint64_t para, char **out_utf8, GError **error) {
  uint64_t buf = 0;
  if (nl_bridge_check(b, nl_doc_paragraph_text(b->ctx, doc, para, &buf), "nl_doc_paragraph_text", error) != NL_OK) {
    return false;
  }
  return take_buf_utf8(b, buf, out_utf8, NULL, error);
}

bool nl_bridge_doc_is_dirty(NlBridge *b, uint64_t doc, bool *out_dirty, GError **error) {
  uint32_t d = 0;
  if (nl_bridge_check(b, nl_doc_is_dirty(b->ctx, doc, &d), "nl_doc_is_dirty", error) != NL_OK) {
    return false;
  }
  *out_dirty = (d != 0);
  return true;
}

bool nl_bridge_doc_fidelity_report(NlBridge *b, uint64_t doc, NlFidelityReport *out_rep, GError **error) {
  uint64_t buf = 0;
  if (nl_bridge_check(b, nl_doc_fidelity_report(b->ctx, doc, &buf), "nl_doc_fidelity_report", error) != NL_OK) {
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
  if (nl_bridge_check(b, nl_doc_layout(b->ctx, doc, width_milli_pt, &buf), "nl_doc_layout", error) != NL_OK) {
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

bool nl_bridge_command_list(NlBridge *b, NlCommandList *out_cmds, GError **error) {
  uint64_t buf = 0;
  if (nl_bridge_check(b, nl_command_list(b->ctx, &buf), "nl_command_list", error) != NL_OK) {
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
  return nl_bridge_check(b, nl_txn_begin(b->ctx, doc, out_txn), "nl_txn_begin", error) == NL_OK;
}

bool nl_bridge_txn_insert_text(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                               const char *utf8, size_t len, GError **error) {
  return nl_bridge_check(b, nl_txn_insert_text(b->ctx, txn, para, byte_offset, (const uint8_t *)utf8, len),
                         "nl_txn_insert_text", error) == NL_OK;
}

bool nl_bridge_txn_delete_text(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                               uint64_t byte_len, GError **error) {
  return nl_bridge_check(b, nl_txn_delete_text(b->ctx, txn, para, byte_offset, byte_len),
                         "nl_txn_delete_text", error) == NL_OK;
}

bool nl_bridge_txn_set_format(NlBridge *b, uint64_t txn, uint64_t para, uint64_t byte_offset,
                              uint64_t byte_len, uint32_t mask, uint32_t values, GError **error) {
  return nl_bridge_check(b, nl_txn_set_format(b->ctx, txn, para, byte_offset, byte_len, mask, values),
                         "nl_txn_set_format", error) == NL_OK;
}

bool nl_bridge_txn_commit(NlBridge *b, uint64_t txn, GError **error) {
  return nl_bridge_check(b, nl_txn_commit(b->ctx, txn), "nl_txn_commit", error) == NL_OK;
}

bool nl_bridge_txn_abort(NlBridge *b, uint64_t txn, GError **error) {
  return nl_bridge_check(b, nl_txn_abort(b->ctx, txn), "nl_txn_abort", error) == NL_OK;
}

bool nl_bridge_doc_mark_saved(NlBridge *b, uint64_t doc, GError **error) {
  if (!b || !b->initialized || doc == 0) return false;
  if (b->trapped) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL, "Core context trapped");
    return false;
  }
#if defined(NL_ABI_MINOR) && NL_ABI_MINOR >= 1
  return nl_bridge_check(b, nl_doc_mark_saved(b->ctx, doc), "nl_doc_mark_saved", error) == NL_OK;
#else
  /* v1.0 core clears dirty in nl_doc_save_docx; v1.1 core requires nl_doc_mark_saved. */
  (void)doc;
  (void)error;
  return true;
#endif
}

bool nl_bridge_doc_boundary(NlBridge *b, uint64_t doc, uint64_t para, uint64_t byte_offset,
                            uint32_t kind, uint32_t dir, uint64_t *out_byte_offset, GError **error) {
  if (!b || !b->initialized || doc == 0 || !out_byte_offset) return false;
  if (b->trapped) {
    g_set_error(error, NL_BRIDGE_ERROR, NL_E_INTERNAL, "Core context trapped");
    return false;
  }
#if defined(NL_ABI_MINOR) && NL_ABI_MINOR >= 1
  return nl_bridge_check(
             b, nl_doc_boundary(b->ctx, doc, para, byte_offset, kind, dir, out_byte_offset),
             "nl_doc_boundary", error) == NL_OK;
#else
  /*
   * TODO(BRIDGE v1.1): Remove this fallback once core exports nl_doc_boundary()
   * (UAX #29 grapheme/word boundaries). Until then, ALL boundary stepping stays
   * isolated behind this single function with zero segmentation logic in nl_canvas.c.
   */
  char *text = NULL;
  if (!nl_bridge_doc_paragraph_text(b, doc, para, &text, error)) return false;
  size_t len = strlen(text);
  size_t off = (size_t)MIN(byte_offset, (uint64_t)len);
  while (off > 0 && off < len && (((uint8_t)text[off]) & 0xC0u) == 0x80u) off--;

  if (kind == NL_BOUNDARY_WORD) {
    if (dir == NL_DIR_PREV) {
      while (off > 0) {
        const char *prev = g_utf8_find_prev_char(text, text + off);
        gunichar ch = prev ? g_utf8_get_char(prev) : 0;
        if (prev && !g_unichar_isspace(ch)) break;
        off = prev ? (size_t)(prev - text) : 0;
      }
      while (off > 0) {
        const char *prev = g_utf8_find_prev_char(text, text + off);
        gunichar ch = prev ? g_utf8_get_char(prev) : 0;
        if (!prev || g_unichar_isspace(ch)) break;
        off = (size_t)(prev - text);
      }
    } else {
      while (off < len) {
        const char *next = g_utf8_find_next_char(text + off, text + len);
        gunichar ch = g_utf8_get_char(text + off);
        off = next ? (size_t)(next - text) : len;
        if (g_unichar_isspace(ch)) break;
      }
      while (off < len) {
        gunichar ch = g_utf8_get_char(text + off);
        if (!g_unichar_isspace(ch)) break;
        const char *next = g_utf8_find_next_char(text + off, text + len);
        off = next ? (size_t)(next - text) : len;
      }
    }
  } else {
    if (dir == NL_DIR_PREV) {
      if (off > 0) {
        const char *prev = g_utf8_find_prev_char(text, text + off);
        off = prev ? (size_t)(prev - text) : 0;
      }
    } else {
      if (off < len) {
        const char *next = g_utf8_find_next_char(text + off, text + len);
        off = next ? (size_t)(next - text) : len;
      }
    }
  }
  *out_byte_offset = (uint64_t)off;
  g_free(text);
  return true;
#endif
}

bool nl_bridge_doc_undo(NlBridge *b, uint64_t doc, bool *out_did, GError **error) {
  uint32_t did = 0;
  if (nl_bridge_check(b, nl_doc_undo(b->ctx, doc, &did), "nl_doc_undo", error) != NL_OK) {
    return false;
  }
  *out_did = (did != 0);
  return true;
}

bool nl_bridge_doc_redo(NlBridge *b, uint64_t doc, bool *out_did, GError **error) {
  uint32_t did = 0;
  if (nl_bridge_check(b, nl_doc_redo(b->ctx, doc, &did), "nl_doc_redo", error) != NL_OK) {
    return false;
  }
  *out_did = (did != 0);
  return true;
}
