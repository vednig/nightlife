#include <adwaita.h>
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nightlife.h"
#include "nl_bridge.h"
#include "nl_canvas.h"

#define STUB_ASSERT(cond)                                                        \
  do {                                                                           \
    if (!(cond)) {                                                               \
      fprintf(stderr, "STUB TEST FAILED (%s:%d): %s\n", __FILE__, __LINE__,      \
              #cond);                                                            \
      abort();                                                                   \
    }                                                                            \
  } while (0)

typedef enum {
  OP_NONE = 0,
  OP_CTX_NEW,
  OP_CTX_FREE,
  OP_CTX_LAST_ERROR,
  OP_BUF_LEN,
  OP_BUF_COPY,
  OP_BUF_FREE,
  OP_DOC_NEW,
  OP_DOC_SAVE,
  OP_DOC_CLOSE,
  OP_DOC_PARA_COUNT,
  OP_DOC_PARA_TEXT,
  OP_DOC_BOUNDARY,
  OP_DOC_LAYOUT_RANGE,
  OP_TXN_BEGIN,
  OP_TXN_INSERT,
  OP_TXN_DELETE,
  OP_TXN_SET_FORMAT,
  OP_TXN_COMMIT,
  OP_TXN_ABORT,
} StubOp;

typedef struct {
  int32_t trap_code;
  char trap_msg[128];

  bool override_abi_minor;
  uint32_t fake_abi_minor;

  StubOp trap_on_op;
  int trap_after_n;
  StubOp non_trap_err_op;
  int32_t non_trap_err_code;
  char last_error_msg[256];

  int call_count;
  StubOp call_log[256];
  int calls_after_trap;
  bool trapped_fired;

  int abort_count;
  uint32_t last_boundary_kind;
  uint32_t last_boundary_dir;

  int delete_call_count;
  uint64_t last_del_para;
  uint64_t last_del_off;
  uint64_t last_del_len;

  int insert_call_count;
  char last_insert_text[256];

  int set_format_call_count;
  uint32_t last_fmt_mask;
  uint32_t last_fmt_val;
  int begin_call_count;
  int commit_call_count;

  char *paras[8];
  size_t n_paras;
  bool in_txn;

  char *txn_saved_paras[8];
  size_t txn_saved_n_paras;

  char *buf_data[64];
  size_t buf_len[64];
  uint64_t next_buf;
} BridgeStub;

static BridgeStub g_stub;

static void stub_reset(void) {
  for (size_t i = 0; i < G_N_ELEMENTS(g_stub.paras); i++) g_free(g_stub.paras[i]);
  for (size_t i = 0; i < G_N_ELEMENTS(g_stub.txn_saved_paras); i++) g_free(g_stub.txn_saved_paras[i]);
  for (size_t i = 0; i < G_N_ELEMENTS(g_stub.buf_data); i++) g_free(g_stub.buf_data[i]);
  memset(&g_stub, 0, sizeof(g_stub));
  g_stub.next_buf = 1;
}

static void record_call(StubOp op) {
  if (g_stub.call_count < (int)G_N_ELEMENTS(g_stub.call_log)) {
    g_stub.call_log[g_stub.call_count++] = op;
  }
  if (g_stub.trapped_fired && op != OP_CTX_FREE) {
    g_stub.calls_after_trap++;
  }
}

static bool maybe_trap(StubOp op, int32_t *out_status) {
  if (g_stub.trap_on_op == op) {
    if (g_stub.trap_after_n > 0) {
      g_stub.trap_after_n--;
    } else {
      g_stub.trap_code = 42;
      snprintf(g_stub.trap_msg, sizeof(g_stub.trap_msg), "injected trap in op %d", (int)op);
      g_stub.trapped_fired = true;
      *out_status = 0;
      return true;
    }
  }
  if (g_stub.non_trap_err_op == op) {
    g_stub.non_trap_err_op = OP_NONE;
    *out_status = g_stub.non_trap_err_code;
    return true;
  }
  return false;
}

static uint64_t alloc_stub_buf(const char *s, size_t len) {
  uint64_t id = g_stub.next_buf++;
  size_t slot = (size_t)(id % G_N_ELEMENTS(g_stub.buf_data));
  g_free(g_stub.buf_data[slot]);
  g_stub.buf_data[slot] = g_malloc(len + 1);
  if (len > 0) memcpy(g_stub.buf_data[slot], s, len);
  g_stub.buf_data[slot][len] = '\0';
  g_stub.buf_len[slot] = len;
  return id;
}

/* ---- C ABI stub definitions linked in place of libnightlife_core.a ---- */

int32_t blood_thread_enter(void) { return 0; }
void blood_thread_leave(void) {}
int32_t blood_last_trap_code(void) { return g_stub.trap_code; }
const char *blood_last_trap_msg(void) { return g_stub.trap_code ? g_stub.trap_msg : NULL; }

uint32_t nl_abi_version(void) {
  uint32_t minor = g_stub.override_abi_minor ? g_stub.fake_abi_minor : NL_ABI_MINOR;
  return (NL_ABI_MAJOR << 16) | minor;
}

int32_t nl_ctx_new(uint32_t major, uint32_t minor, uint64_t *out_ctx) {
  record_call(OP_CTX_NEW);
  uint32_t core_minor = g_stub.override_abi_minor ? g_stub.fake_abi_minor : NL_ABI_MINOR;
  if (major != NL_ABI_MAJOR || minor > core_minor) {
    *out_ctx = 0;
    return NL_E_VERSION;
  }
  *out_ctx = 1;
  return NL_OK;
}

int32_t nl_ctx_free(uint64_t ctx) {
  (void)ctx;
  record_call(OP_CTX_FREE);
  return NL_OK;
}

int32_t nl_ctx_last_error(uint64_t ctx, uint64_t *out_buf) {
  (void)ctx;
  record_call(OP_CTX_LAST_ERROR);
  int32_t st = NL_OK;
  if (maybe_trap(OP_CTX_LAST_ERROR, &st)) return st;
  const char *msg = g_stub.last_error_msg[0] ? g_stub.last_error_msg : "stub error detail";
  *out_buf = alloc_stub_buf(msg, strlen(msg));
  return NL_OK;
}

int32_t nl_buf_len(uint64_t ctx, uint64_t buf, uint64_t *out_len) {
  (void)ctx;
  record_call(OP_BUF_LEN);
  int32_t st = NL_OK;
  if (maybe_trap(OP_BUF_LEN, &st)) return st;
  size_t slot = (size_t)(buf % G_N_ELEMENTS(g_stub.buf_data));
  *out_len = (uint64_t)g_stub.buf_len[slot];
  return NL_OK;
}

int32_t nl_buf_copy(uint64_t ctx, uint64_t buf, uint8_t *dst, size_t dst_len) {
  (void)ctx;
  record_call(OP_BUF_COPY);
  int32_t st = NL_OK;
  if (maybe_trap(OP_BUF_COPY, &st)) return st;
  size_t slot = (size_t)(buf % G_N_ELEMENTS(g_stub.buf_data));
  size_t n = MIN(dst_len, g_stub.buf_len[slot]);
  if (n > 0) memcpy(dst, g_stub.buf_data[slot], n);
  return NL_OK;
}

int32_t nl_buf_free(uint64_t ctx, uint64_t buf) {
  (void)ctx;
  (void)buf;
  record_call(OP_BUF_FREE);
  int32_t st = NL_OK;
  if (maybe_trap(OP_BUF_FREE, &st)) return st;
  return NL_OK;
}

int32_t nl_doc_new(uint64_t ctx, uint64_t *out_doc) {
  (void)ctx;
  record_call(OP_DOC_NEW);
  g_stub.n_paras = 1;
  g_stub.paras[0] = g_strdup("");
  *out_doc = 10;
  return NL_OK;
}

int32_t nl_doc_open_docx(uint64_t ctx, const uint8_t *bytes, size_t len, uint64_t *out_doc) {
  (void)ctx; (void)bytes; (void)len;
  *out_doc = 10;
  return NL_OK;
}

int32_t nl_doc_save_docx(uint64_t ctx, uint64_t doc, uint64_t *out_buf) {
  (void)ctx; (void)doc;
  record_call(OP_DOC_SAVE);
  int32_t st = NL_OK;
  if (maybe_trap(OP_DOC_SAVE, &st)) return st;
  *out_buf = alloc_stub_buf("PKZIPDUMMY", 10);
  return NL_OK;
}

int32_t nl_doc_mark_saved(uint64_t ctx, uint64_t doc) {
  (void)ctx; (void)doc;
  return NL_OK;
}

int32_t nl_doc_close(uint64_t ctx, uint64_t doc) {
  (void)ctx; (void)doc;
  record_call(OP_DOC_CLOSE);
  return NL_OK;
}

int32_t nl_doc_paragraph_count(uint64_t ctx, uint64_t doc, uint64_t *out_n) {
  (void)ctx; (void)doc;
  record_call(OP_DOC_PARA_COUNT);
  *out_n = (uint64_t)g_stub.n_paras;
  return NL_OK;
}

int32_t nl_doc_paragraph_text(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t *out_buf) {
  (void)ctx; (void)doc;
  record_call(OP_DOC_PARA_TEXT);
  if (para >= g_stub.n_paras) return NL_E_RANGE;
  const char *t = g_stub.paras[para] ? g_stub.paras[para] : "";
  *out_buf = alloc_stub_buf(t, strlen(t));
  return NL_OK;
}

int32_t nl_doc_fidelity_report(uint64_t ctx, uint64_t doc, uint64_t *out_buf) {
  (void)ctx; (void)doc;
  const char *rep = "{\"format\":\"docx\",\"level\":\"F1\",\"preserved_parts\":[],\"unsupported\":[],\"content_loss\":false}";
  *out_buf = alloc_stub_buf(rep, strlen(rep));
  return NL_OK;
}

int32_t nl_doc_is_dirty(uint64_t ctx, uint64_t doc, uint32_t *out_dirty) {
  (void)ctx; (void)doc;
  *out_dirty = 0;
  return NL_OK;
}

int32_t nl_doc_boundary(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t byte_offset,
                        uint32_t kind, uint32_t dir, uint64_t *out_byte_offset) {
  (void)ctx; (void)doc; (void)para;
  record_call(OP_DOC_BOUNDARY);
  g_stub.last_boundary_kind = kind;
  g_stub.last_boundary_dir = dir;
  *out_byte_offset = byte_offset;
  return NL_OK;
}

int32_t nl_txn_begin(uint64_t ctx, uint64_t doc, uint64_t *out_txn) {
  (void)ctx; (void)doc;
  record_call(OP_TXN_BEGIN);
  g_stub.begin_call_count++;
  for (size_t i = 0; i < G_N_ELEMENTS(g_stub.txn_saved_paras); i++) {
    g_free(g_stub.txn_saved_paras[i]);
    g_stub.txn_saved_paras[i] = (i < g_stub.n_paras && g_stub.paras[i]) ? g_strdup(g_stub.paras[i]) : NULL;
  }
  g_stub.txn_saved_n_paras = g_stub.n_paras;
  g_stub.in_txn = true;
  *out_txn = 100;
  return NL_OK;
}

int32_t nl_txn_insert_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset,
                           const uint8_t *text, size_t len) {
  (void)ctx; (void)txn;
  record_call(OP_TXN_INSERT);
  int32_t st = NL_OK;
  if (maybe_trap(OP_TXN_INSERT, &st)) return st;
  g_stub.insert_call_count++;
  size_t copy_n = MIN(len, sizeof(g_stub.last_insert_text) - 1);
  memcpy(g_stub.last_insert_text, text, copy_n);
  g_stub.last_insert_text[copy_n] = '\0';

  if (para < g_stub.n_paras && g_stub.paras[para]) {
    GString *gs = g_string_new(g_stub.paras[para]);
    g_string_insert_len(gs, (gssize)MIN(byte_offset, gs->len), (const char *)text, (gssize)len);
    g_free(g_stub.paras[para]);
    g_stub.paras[para] = g_string_free(gs, FALSE);
  }
  return NL_OK;
}

int32_t nl_txn_delete_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset,
                           uint64_t byte_len) {
  (void)ctx; (void)txn;
  record_call(OP_TXN_DELETE);
  int32_t st = NL_OK;
  if (maybe_trap(OP_TXN_DELETE, &st)) return st;
  g_stub.delete_call_count++;
  g_stub.last_del_para = para;
  g_stub.last_del_off = byte_offset;
  g_stub.last_del_len = byte_len;

  if (para >= g_stub.n_paras) return NL_E_RANGE;
  size_t cur_len = strlen(g_stub.paras[para]);
  if (byte_offset + byte_len <= cur_len) {
    memmove(g_stub.paras[para] + byte_offset,
            g_stub.paras[para] + byte_offset + byte_len,
            cur_len - (size_t)(byte_offset + byte_len) + 1);
    return NL_OK;
  }
  uint64_t rem = byte_len - (cur_len - byte_offset);
  while (rem > 0 && para + 1 < g_stub.n_paras) {
    rem--; /* 1 byte per break */
    size_t nlen = strlen(g_stub.paras[para + 1]);
    if (rem > nlen && para + 2 < g_stub.n_paras) {
      rem -= nlen;
      g_free(g_stub.paras[para + 1]);
      memmove(&g_stub.paras[para + 1], &g_stub.paras[para + 2],
              (g_stub.n_paras - (para + 2)) * sizeof(char *));
      g_stub.n_paras--;
      g_stub.paras[g_stub.n_paras] = NULL;
      continue;
    }
    size_t cut = (size_t)MIN(rem, (uint64_t)nlen);
    char *joined = g_strdup_printf("%.*s%s", (int)byte_offset, g_stub.paras[para],
                                   g_stub.paras[para + 1] + cut);
    g_free(g_stub.paras[para]);
    g_stub.paras[para] = joined;
    g_free(g_stub.paras[para + 1]);
    memmove(&g_stub.paras[para + 1], &g_stub.paras[para + 2],
            (g_stub.n_paras - (para + 2)) * sizeof(char *));
    g_stub.n_paras--;
    g_stub.paras[g_stub.n_paras] = NULL;
    rem = 0;
  }
  return NL_OK;
}

int32_t nl_txn_set_format(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset,
                          uint64_t byte_len, uint32_t mask, uint32_t values) {
  (void)ctx; (void)txn; (void)para; (void)byte_offset; (void)byte_len;
  record_call(OP_TXN_SET_FORMAT);
  int32_t st = NL_OK;
  if (maybe_trap(OP_TXN_SET_FORMAT, &st)) return st;
  g_stub.set_format_call_count++;
  g_stub.last_fmt_mask = mask;
  g_stub.last_fmt_val = values;
  return NL_OK;
}

static void stub_rollback_txn(void) {
  for (size_t i = 0; i < G_N_ELEMENTS(g_stub.paras); i++) {
    g_free(g_stub.paras[i]);
    g_stub.paras[i] = (i < g_stub.txn_saved_n_paras && g_stub.txn_saved_paras[i])
                          ? g_strdup(g_stub.txn_saved_paras[i])
                          : NULL;
  }
  g_stub.n_paras = g_stub.txn_saved_n_paras;
  g_stub.in_txn = false;
}

int32_t nl_txn_commit(uint64_t ctx, uint64_t txn) {
  (void)ctx; (void)txn;
  record_call(OP_TXN_COMMIT);
  g_stub.commit_call_count++;
  int32_t st = NL_OK;
  if (maybe_trap(OP_TXN_COMMIT, &st)) {
    /* Spec 79b4ed0: commit failure (NL_E_UNSUPPORTED) already undoes & closes the transaction */
    stub_rollback_txn();
    return st;
  }
  g_stub.in_txn = false;
  return NL_OK;
}

int32_t nl_txn_abort(uint64_t ctx, uint64_t txn) {
  (void)ctx; (void)txn;
  record_call(OP_TXN_ABORT);
  g_stub.abort_count++;
  stub_rollback_txn();
  return NL_OK;
}

int32_t nl_doc_undo(uint64_t ctx, uint64_t doc, uint32_t *out_did) {
  (void)ctx; (void)doc; *out_did = 0; return NL_OK;
}
int32_t nl_doc_redo(uint64_t ctx, uint64_t doc, uint32_t *out_did) {
  (void)ctx; (void)doc; *out_did = 0; return NL_OK;
}

/* Note: full nl_doc_layout is intentionally NOT stubbed; link proves shell uses nl_doc_layout_range only. */
int32_t nl_doc_layout_range(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt,
                            uint64_t y_from, uint64_t y_to, uint64_t *out_buf) {
  (void)ctx; (void)doc; (void)width_milli_pt; (void)y_from; (void)y_to;
  record_call(OP_DOC_LAYOUT_RANGE);
  const char *dl =
      "{\"v\":1,\"page\":{\"w\":612000,\"h\":792000,\"margin\":72000,"
      "\"margins\":{\"top\":72000,\"right\":72000,\"bottom\":72000,\"left\":72000}},"
      "\"pages\":1,\"total_h\":792000,\"rev\":1,\"lines\":[],\"blocks\":[]}";
  *out_buf = alloc_stub_buf(dl, strlen(dl));
  return NL_OK;
}

int32_t nl_command_list(uint64_t ctx, uint64_t *out_buf) {
  (void)ctx;
  *out_buf = alloc_stub_buf("[]", 2);
  return NL_OK;
}

/* ---- PL-022 acceptance tests ---- */

static void test_pl022_trap_in_buf_len(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));
  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));

  g_stub.trap_on_op = OP_BUF_LEN;
  char *out = NULL;
  bool ok = nl_bridge_doc_paragraph_text(&b, doc, 0, &out, &err);
  STUB_ASSERT(!ok);
  STUB_ASSERT(out == NULL);
  STUB_ASSERT(b.trapped);
  STUB_ASSERT(err != NULL && err->domain == NL_BRIDGE_ERROR && err->code == NL_E_TRAP);
  /* No nl_buf_free or nl_ctx_last_error called after trap */
  STUB_ASSERT(g_stub.calls_after_trap == 0);
  g_clear_error(&err);

  /* Subsequent bridge calls on the trapped bridge must not invoke core functions and return NL_E_TRAP */
  STUB_ASSERT(!nl_bridge_doc_close(&b, doc, &err));
  STUB_ASSERT(err != NULL && err->code == NL_E_TRAP);
  STUB_ASSERT(g_stub.calls_after_trap == 0);
  g_clear_error(&err);
  nl_bridge_shutdown(&b);
}

static void test_pl022_trap_in_buf_copy(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));
  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));

  g_stub.trap_on_op = OP_BUF_COPY;
  GBytes *bytes = NULL;
  bool ok = nl_bridge_doc_save_docx(&b, doc, &bytes, &err);
  STUB_ASSERT(!ok);
  STUB_ASSERT(bytes == NULL);
  STUB_ASSERT(b.trapped);
  STUB_ASSERT(err != NULL && err->domain == NL_BRIDGE_ERROR && err->code == NL_E_TRAP);
  STUB_ASSERT(g_stub.calls_after_trap == 0);
  g_clear_error(&err);
  nl_bridge_shutdown(&b);
}

static void test_pl022_trap_in_buf_free_cleanup(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));
  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));

  g_stub.trap_on_op = OP_BUF_FREE;
  char *out = NULL;
  bool ok = nl_bridge_doc_paragraph_text(&b, doc, 0, &out, &err);
  STUB_ASSERT(!ok);
  STUB_ASSERT(out == NULL);
  STUB_ASSERT(b.trapped);
  STUB_ASSERT(err != NULL && err->domain == NL_BRIDGE_ERROR && err->code == NL_E_TRAP);
  STUB_ASSERT(g_stub.calls_after_trap == 0);
  g_clear_error(&err);
  nl_bridge_shutdown(&b);
}

static void test_pl022_trap_in_detail_buf_copy(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));
  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));

  /* Request para 99 -> triggers NL_E_RANGE -> nl_ctx_last_error -> read_buf_utf8_checked -> trap on nl_buf_copy */
  g_stub.trap_on_op = OP_BUF_COPY;
  char *out = NULL;
  bool ok = nl_bridge_doc_paragraph_text(&b, doc, 99, &out, &err);
  STUB_ASSERT(!ok);
  STUB_ASSERT(b.trapped);
  STUB_ASSERT(err != NULL && err->domain == NL_BRIDGE_ERROR && err->code == NL_E_TRAP);
  STUB_ASSERT(g_stub.calls_after_trap == 0);
  g_clear_error(&err);
  nl_bridge_shutdown(&b);
}

/* ---- PL-013 acceptance test: 3-para selection deleted in ONE call + replacement ---- */

static void test_pl013_single_call_cross_para_delete(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));

  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));
  g_free(g_stub.paras[0]);
  g_stub.paras[0] = g_strdup("Alpha"); /* len 5 */
  g_stub.paras[1] = g_strdup("Beta");  /* len 4 */
  g_stub.paras[2] = g_strdup("Gamma"); /* len 5 */
  g_stub.n_paras = 3;

  GtkWidget *w = night_word_canvas_new(&b);
  g_object_ref_sink(w);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(w);
  night_word_canvas_set_document(canvas, doc);

  /* 1. Delete selection (0, 2)..(2, 3) ("pha\nBeta\nGam" = (5-2) + (4+1) + 1 + 3 = 12 bytes) */
  g_stub.delete_call_count = 0;
  night_word_canvas_select_range(canvas, 0, 2, 2, 3);
  STUB_ASSERT(night_word_canvas_backspace(canvas, &err));
  STUB_ASSERT(g_stub.delete_call_count == 1);
  STUB_ASSERT(g_stub.last_del_para == 0);
  STUB_ASSERT(g_stub.last_del_off == 2);
  STUB_ASSERT(g_stub.last_del_len == 12);
  STUB_ASSERT(g_stub.n_paras == 1);
  STUB_ASSERT(strcmp(g_stub.paras[0], "Alma") == 0);

  /* 2. Reset 3-para doc and type replacement "X" over (0, 2)..(2, 3) */
  g_free(g_stub.paras[0]);
  g_stub.paras[0] = g_strdup("Alpha");
  g_stub.paras[1] = g_strdup("Beta");
  g_stub.paras[2] = g_strdup("Gamma");
  g_stub.n_paras = 3;
  night_word_canvas_set_document(canvas, doc);

  g_stub.delete_call_count = 0;
  g_stub.insert_call_count = 0;
  night_word_canvas_select_range(canvas, 0, 2, 2, 3);
  STUB_ASSERT(night_word_canvas_insert_text_at_caret(canvas, "X", &err));
  STUB_ASSERT(g_stub.delete_call_count == 1);
  STUB_ASSERT(g_stub.last_del_para == 0);
  STUB_ASSERT(g_stub.last_del_off == 2);
  STUB_ASSERT(g_stub.last_del_len == 12);
  STUB_ASSERT(g_stub.insert_call_count == 1);
  STUB_ASSERT(strcmp(g_stub.last_insert_text, "X") == 0);
  STUB_ASSERT(g_stub.n_paras == 1);
  STUB_ASSERT(strcmp(g_stub.paras[0], "AlXma") == 0);

  g_object_unref(w);
  nl_bridge_shutdown(&b);
}

static void test_internal_error_without_trap_keeps_doc_valid(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));

  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));
  uint64_t txn = 0;
  STUB_ASSERT(nl_bridge_txn_begin(&b, doc, &txn, &err));
  STUB_ASSERT(nl_bridge_txn_insert_text(&b, txn, 0, 0, "Safe", 4, &err));
  STUB_ASSERT(nl_bridge_txn_commit(&b, txn, &err));

  /* Inject non-trap NL_E_INTERNAL (trap_code == 0) during nl_doc_save_docx */
  g_stub.non_trap_err_op = OP_DOC_SAVE;
  g_stub.non_trap_err_code = NL_E_INTERNAL;
  GBytes *bytes = NULL;
  bool ok = nl_bridge_doc_save_docx(&b, doc, &bytes, &err);
  STUB_ASSERT(!ok);
  STUB_ASSERT(bytes == NULL);
  STUB_ASSERT(!b.trapped); /* Context is dead ONLY after a trap */
  STUB_ASSERT(err != NULL && err->domain == NL_BRIDGE_ERROR && err->code == NL_E_INTERNAL);
  g_clear_error(&err);

  /* Same context and same document remain usable for subsequent edits and saves */
  STUB_ASSERT(nl_bridge_txn_begin(&b, doc, &txn, &err));
  STUB_ASSERT(nl_bridge_txn_insert_text(&b, txn, 0, 4, "!", 1, &err));
  STUB_ASSERT(nl_bridge_txn_commit(&b, txn, &err));

  char *txt = NULL;
  STUB_ASSERT(nl_bridge_doc_paragraph_text(&b, doc, 0, &txt, &err));
  STUB_ASSERT(strcmp(txt, "Safe!") == 0);
  g_free(txt);

  STUB_ASSERT(nl_bridge_doc_save_docx(&b, doc, &bytes, &err));
  STUB_ASSERT(bytes != NULL);
  g_bytes_unref(bytes);
  STUB_ASSERT(!b.trapped);
  nl_bridge_shutdown(&b);
}

static void test_v13_word_start_end_and_huge_edit_unsupported(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));
  STUB_ASSERT(nl_bridge_has_v13(&b));

  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));
  g_free(g_stub.paras[0]);
  g_stub.paras[0] = g_strdup("Keep this document");

  GtkWidget *w = night_word_canvas_new(&b);
  g_object_ref_sink(w);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(w);
  night_word_canvas_set_document(canvas, doc);

  /* (1) Verify Ctrl+Right / Ctrl+Left dispatch NL_BOUNDARY_WORD_END / NL_BOUNDARY_WORD_START */
  night_word_canvas_select_range(canvas, 0, 2, 0, 2);
  night_word_canvas_move_word(canvas, +1, false);
  STUB_ASSERT(g_stub.last_boundary_kind == NL_BOUNDARY_WORD_END);
  STUB_ASSERT(g_stub.last_boundary_dir == NL_DIR_NEXT);
  night_word_canvas_move_word(canvas, -1, false);
  STUB_ASSERT(g_stub.last_boundary_kind == NL_BOUNDARY_WORD_START);
  STUB_ASSERT(g_stub.last_boundary_dir == NL_DIR_PREV);

  /* (2) Huge-edit NL_E_UNSUPPORTED on insert, delete, and set_format shows nl_ctx_last_error and changes nothing */
  snprintf(g_stub.last_error_msg, sizeof(g_stub.last_error_msg),
           "This edit exceeds the document memory limit.");

  night_word_canvas_select_range(canvas, 0, 4, 0, 4);
  g_stub.non_trap_err_op = OP_TXN_INSERT;
  g_stub.non_trap_err_code = NL_E_UNSUPPORTED;
  STUB_ASSERT(!night_word_canvas_insert_text_at_caret(canvas, "HugeText", &err));
  STUB_ASSERT(err != NULL && err->code == NL_E_UNSUPPORTED);
  STUB_ASSERT(strcmp(err->message, "This edit exceeds the document memory limit.") == 0);
  STUB_ASSERT(!b.trapped && g_stub.abort_count == 1);
  STUB_ASSERT(strcmp(g_stub.paras[0], "Keep this document") == 0);
  g_clear_error(&err);

  /* Also when replacing a selection (delete succeeds inside txn, insert fails -> caret/selection restored) */
  night_word_canvas_select_range(canvas, 0, 0, 0, 4);
  g_stub.non_trap_err_op = OP_TXN_DELETE;
  g_stub.non_trap_err_code = NL_E_UNSUPPORTED;
  STUB_ASSERT(!night_word_canvas_backspace(canvas, &err));
  STUB_ASSERT(err != NULL && err->code == NL_E_UNSUPPORTED);
  STUB_ASSERT(strcmp(err->message, "This edit exceeds the document memory limit.") == 0);
  STUB_ASSERT(!b.trapped && g_stub.abort_count == 2);
  STUB_ASSERT(strcmp(g_stub.paras[0], "Keep this document") == 0);
  g_clear_error(&err);

  g_stub.non_trap_err_op = OP_TXN_SET_FORMAT;
  g_stub.non_trap_err_code = NL_E_UNSUPPORTED;
  STUB_ASSERT(!night_word_canvas_toggle_format(canvas, NL_FORMAT_BOLD, &err));
  STUB_ASSERT(err != NULL && err->code == NL_E_UNSUPPORTED);
  STUB_ASSERT(strcmp(err->message, "This edit exceeds the document memory limit.") == 0);
  STUB_ASSERT(!b.trapped && g_stub.abort_count == 3);
  STUB_ASSERT(strcmp(g_stub.paras[0], "Keep this document") == 0);
  g_clear_error(&err);

  /* Document and caret selection remain intact for a normal edit afterward */
  char *sel = night_word_canvas_get_selected_text(canvas);
  STUB_ASSERT(sel && strcmp(sel, "Keep") == 0);
  g_free(sel);

  g_object_unref(w);
  nl_bridge_shutdown(&b);
}

static void test_commit_unsupported_no_abort_and_pending_caret_fmt(void) {
  stub_reset();
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(nl_bridge_init(&b, &err));

  uint64_t doc = 0;
  STUB_ASSERT(nl_bridge_doc_new(&b, &doc, &err));
  g_free(g_stub.paras[0]);
  g_stub.paras[0] = g_strdup("Keep this");

  GtkWidget *w = night_word_canvas_new(&b);
  g_object_ref_sink(w);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(w);
  night_word_canvas_set_document(canvas, doc);

  snprintf(g_stub.last_error_msg, sizeof(g_stub.last_error_msg),
           "This change can't be saved correctly, so it was not made. Nothing was changed.");

  /* (1a) insert over selection: nl_txn_commit returns NL_E_UNSUPPORTED -> NO nl_txn_abort, selection/caret restored */
  night_word_canvas_select_range(canvas, 0, 5, 0, 9);
  g_stub.non_trap_err_op = OP_TXN_COMMIT;
  g_stub.non_trap_err_code = NL_E_UNSUPPORTED;
  STUB_ASSERT(!night_word_canvas_insert_text_at_caret(canvas, "Repl", &err));
  STUB_ASSERT(err != NULL && err->code == NL_E_UNSUPPORTED);
  STUB_ASSERT(strcmp(err->message, g_stub.last_error_msg) == 0);
  STUB_ASSERT(g_stub.abort_count == 0);
  STUB_ASSERT(!g_stub.in_txn && !b.trapped);
  STUB_ASSERT(strcmp(g_stub.paras[0], "Keep this") == 0);
  uint64_t cp = 0, cb = 0;
  night_word_canvas_get_caret(canvas, &cp, &cb);
  STUB_ASSERT(cp == 0 && cb == 9);
  char *sel = night_word_canvas_get_selected_text(canvas);
  STUB_ASSERT(sel && strcmp(sel, "this") == 0);
  g_free(sel);
  g_clear_error(&err);

  /* (1b) backspace over selection: commit returns NL_E_UNSUPPORTED -> NO nl_txn_abort, selection restored */
  g_stub.non_trap_err_op = OP_TXN_COMMIT;
  g_stub.non_trap_err_code = NL_E_UNSUPPORTED;
  STUB_ASSERT(!night_word_canvas_backspace(canvas, &err));
  STUB_ASSERT(err != NULL && err->code == NL_E_UNSUPPORTED);
  STUB_ASSERT(g_stub.abort_count == 0 && !g_stub.in_txn && !b.trapped);
  STUB_ASSERT(strcmp(g_stub.paras[0], "Keep this") == 0);
  sel = night_word_canvas_get_selected_text(canvas);
  STUB_ASSERT(sel && strcmp(sel, "this") == 0);
  g_free(sel);
  g_clear_error(&err);

  /* (2) Ctrl+B / Ctrl+I at collapsed caret: zero-length set_format NOT sent until next insert commits in same txn */
  night_word_canvas_select_range(canvas, 0, 9, 0, 9);
  int begins0 = g_stub.begin_call_count;
  int fmts0 = g_stub.set_format_call_count;
  STUB_ASSERT(night_word_canvas_toggle_format(canvas, NL_FORMAT_BOLD, &err));
  STUB_ASSERT(night_word_canvas_toggle_format(canvas, NL_FORMAT_ITALIC, &err));
  STUB_ASSERT(g_stub.begin_call_count == begins0);
  STUB_ASSERT(g_stub.set_format_call_count == fmts0);

  int commits0 = g_stub.commit_call_count;
  STUB_ASSERT(night_word_canvas_insert_text_at_caret(canvas, "!", &err));
  STUB_ASSERT(g_stub.begin_call_count == begins0 + 1);
  STUB_ASSERT(g_stub.commit_call_count == commits0 + 1);
  STUB_ASSERT(g_stub.set_format_call_count == fmts0 + 1);
  STUB_ASSERT((g_stub.last_fmt_mask & (NL_FORMAT_BOLD | NL_FORMAT_ITALIC)) ==
              (NL_FORMAT_BOLD | NL_FORMAT_ITALIC));
  STUB_ASSERT((g_stub.last_fmt_val & (NL_FORMAT_BOLD | NL_FORMAT_ITALIC)) ==
              (NL_FORMAT_BOLD | NL_FORMAT_ITALIC));
  STUB_ASSERT(strcmp(g_stub.paras[0], "Keep this!") == 0);

  g_object_unref(w);
  nl_bridge_shutdown(&b);
}

static void test_old_core_returns_nl_e_version(void) {
  stub_reset();
  g_stub.override_abi_minor = true;
  g_stub.fake_abi_minor = (NL_ABI_MINOR > 0) ? (NL_ABI_MINOR - 1u) : 0u;
  NlBridge b = {0};
  GError *err = NULL;
  STUB_ASSERT(!nl_bridge_init(&b, &err));
  STUB_ASSERT(err != NULL && err->code == NL_E_VERSION);
  STUB_ASSERT(!b.initialized);
  g_clear_error(&err);
}

int main(void) {
  gtk_init();
  adw_init();

  test_old_core_returns_nl_e_version();
  test_pl022_trap_in_buf_len();
  test_pl022_trap_in_buf_copy();
  test_pl022_trap_in_buf_free_cleanup();
  test_pl022_trap_in_detail_buf_copy();
  test_internal_error_without_trap_keeps_doc_valid();
  test_pl013_single_call_cross_para_delete();
  test_v13_word_start_end_and_huge_edit_unsupported();
  test_commit_unsupported_no_abort_and_pending_caret_fmt();

  printf("PASS: test_bridge_traps (PL-022 stub trap & cleanup checks, PL-013 single-call 3-para range delete)\n");
  return 0;
}
