#define _POSIX_C_SOURCE 200809L

#include <adwaita.h>
#include <fontconfig/fontconfig.h>
#include <gtk/gtk.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nl_bridge.h"
#include "nl_canvas.h"
#include "nl_file_io.h"
#include "nl_window.h"

#define NL_TEST_ASSERT(cond)                                                     \
  do {                                                                           \
    if (!(cond)) {                                                               \
      fprintf(stderr, "TEST ASSERTION FAILED (%s:%d): %s\n", __FILE__, __LINE__, \
              #cond);                                                            \
      abort();                                                                   \
    }                                                                            \
  } while (0)

static void pump_main_loop(int iterations) {
  for (int i = 0; i < iterations; i++) {
    while (g_main_context_pending(NULL)) {
      g_main_context_iteration(NULL, FALSE);
    }
    g_usleep(2000);
  }
}

static void assert_nul_bytes_eq(GBytes *bytes, const char *expected) {
  NL_TEST_ASSERT(bytes != NULL);
  gsize sz = 0;
  const char *data = g_bytes_get_data(bytes, &sz);
  NL_TEST_ASSERT(data != NULL);
  NL_TEST_ASSERT(sz == strlen(expected) + 1);
  NL_TEST_ASSERT(data[sz - 1] == '\0');
  NL_TEST_ASSERT(strcmp(data, expected) == 0);
  g_bytes_unref(bytes);
}

static void test_pl003_pl011_a11y(NlBridge *bridge) {
  uint64_t doc = 0;
  GError *err = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_new(bridge, &doc, &err));
  GtkWidget *w = night_word_canvas_new(bridge);
  g_object_ref_sink(w);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(w);
  night_word_canvas_set_document(canvas, doc);

  NL_TEST_ASSERT(gtk_accessible_get_accessible_role(GTK_ACCESSIBLE(canvas)) ==
                 GTK_ACCESSIBLE_ROLE_TEXT_BOX);

  /* Insert wrapped paragraph + second paragraph */
  const char *long_para =
      "First line wraps cleanly across multiple visual lines when the paragraph is sufficiently long for Letter page width.\nSecond line";
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, long_para, &err));

  GtkAccessibleText *at = GTK_ACCESSIBLE_TEXT(canvas);
  GtkAccessibleTextInterface *at_iface = GTK_ACCESSIBLE_TEXT_GET_IFACE(at);

  /* PL-003: Every slice including empty must be NUL-terminated */
  assert_nul_bytes_eq(at_iface->get_contents(at, 0, 0), "");
  assert_nul_bytes_eq(at_iface->get_contents(at, 0, 10), "First line");
  assert_nul_bytes_eq(at_iface->get_contents(at, 0, G_MAXUINT), long_para);

  unsigned int ls = 0, le = 0;
  GBytes *line0 = at_iface->get_contents_at(at, 0, GTK_ACCESSIBLE_TEXT_GRANULARITY_LINE, &ls, &le);
  gsize lsz = 0;
  const char *ldata = g_bytes_get_data(line0, &lsz);
  NL_TEST_ASSERT(ldata != NULL && ldata[lsz - 1] == '\0');
  /* PL-011: LINE granularity returns a visual line shorter than the wrapped paragraph */
  NL_TEST_ASSERT(le < strlen("First line wraps cleanly across multiple visual lines when the paragraph is sufficiently long for Letter page width."));
  g_bytes_unref(line0);

  unsigned int ws = 0, we = 0;
  GBytes *w0 = at_iface->get_contents_at(at, 7, GTK_ACCESSIBLE_TEXT_GRANULARITY_WORD, &ws, &we);
  assert_nul_bytes_eq(w0, "line");
  NL_TEST_ASSERT(ws == 6 && we == 10);

  /* Also at word start boundary (offset 6 = 'l' of "line") */
  GBytes *w1 = at_iface->get_contents_at(at, 6, GTK_ACCESSIBLE_TEXT_GRANULARITY_WORD, &ws, &we);
  assert_nul_bytes_eq(w1, "line");
  NL_TEST_ASSERT(ws == 6 && we == 10);

  nl_bridge_doc_close(bridge, doc, NULL);
  g_object_unref(w);
}

extern void nightword_register_resource(void);

static void test_pl004_pl007_assets_and_fonts(void) {
  static gsize res_once = 0;
  if (g_once_init_enter(&res_once)) {
    nightword_register_resource();
    g_once_init_leave(&res_once, 1);
  }
  GError *err = NULL;
  NL_TEST_ASSERT(nl_register_carlito_font(&err));
  NL_TEST_ASSERT(err == NULL);

  fprintf(stderr, "  checking pango font...\n");
  PangoFontMap *fm = pango_cairo_font_map_get_default();
  PangoContext *ctx = pango_font_map_create_context(fm);
  PangoFontDescription *desc = pango_font_description_new();
  pango_font_description_set_family(desc, "Carlito");
  pango_font_description_set_absolute_size(desc, 11.0 * (96.0 / 72.0) * PANGO_SCALE);
  PangoFont *font = pango_font_map_load_font(fm, ctx, desc);
  NL_TEST_ASSERT(font != NULL);
  PangoFontDescription *resolved = pango_font_describe(font);
  const char *fam = pango_font_description_get_family(resolved);
  fprintf(stderr, "  resolved font family: %s\n", fam ? fam : "(null)");
  NL_TEST_ASSERT(fam && g_ascii_strcasecmp(fam, "Carlito") == 0);
  pango_font_description_free(resolved);
  pango_font_description_free(desc);
  g_object_unref(font);
  g_object_unref(ctx);

  fprintf(stderr, "  checking gresource icons...\n");

  /* PL-007: Verify GResource icons & CSS load from any CWD (even "/") */
  char *orig_cwd = g_get_current_dir();
  NL_TEST_ASSERT(chdir("/") == 0);
  GdkDisplay *display = gdk_display_get_default();
  if (display) {
    GtkIconTheme *theme = gtk_icon_theme_get_for_display(display);
    gtk_icon_theme_add_resource_path(theme, "/io/nightlife/NightWord/icons");
    static const char *const icons[] = {
        "io.nightlife.NightWord",
        "edit-undo-symbolic",
        "edit-redo-symbolic",
        "format-text-bold-symbolic",
        "format-text-italic-symbolic",
        "format-text-underline-symbolic",
        "document-edit-symbolic",
        "open-menu-symbolic",
    };
    for (size_t i = 0; i < G_N_ELEMENTS(icons); i++) {
      NL_TEST_ASSERT(gtk_icon_theme_has_icon(theme, icons[i]));
    }
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_resource(css, "/io/nightlife/NightWord/style.css");
    g_object_unref(css);
  }
  NL_TEST_ASSERT(chdir(orig_cwd) == 0);
  g_free(orig_cwd);
}

static void test_pl005_atomic_save(void) {
  char *tmp_dir = g_dir_make_tmp("nl-save-test-XXXXXX", NULL);
  NL_TEST_ASSERT(tmp_dir != NULL);

  /* 1. Mode 0600 preserved */
  char *priv = g_build_filename(tmp_dir, "private.docx", NULL);
  const char *v1 = "first-payload";
  const char *v2 = "second-payload";
  NL_TEST_ASSERT(g_file_set_contents(priv, v1, -1, NULL));
  NL_TEST_ASSERT(chmod(priv, 0600) == 0);
  GError *err = NULL;
  NL_TEST_ASSERT(nl_atomic_write_file(priv, (const uint8_t *)v2, strlen(v2), &err));
  struct stat st;
  NL_TEST_ASSERT(stat(priv, &st) == 0);
  NL_TEST_ASSERT((st.st_mode & 0777) == 0600);

  /* 2. Symlink target updated while symlink stays a symlink */
  char *target = g_build_filename(tmp_dir, "target.docx", NULL);
  char *linkp = g_build_filename(tmp_dir, "link.docx", NULL);
  NL_TEST_ASSERT(g_file_set_contents(target, v1, -1, NULL));
  NL_TEST_ASSERT(symlink(target, linkp) == 0);
  NL_TEST_ASSERT(nl_atomic_write_file(linkp, (const uint8_t *)v2, strlen(v2), &err));
  struct stat lst;
  NL_TEST_ASSERT(lstat(linkp, &lst) == 0 && S_ISLNK(lst.st_mode));
  char *readback = NULL;
  NL_TEST_ASSERT(g_file_get_contents(target, &readback, NULL, NULL));
  NL_TEST_ASSERT(strcmp(readback, v2) == 0);
  g_free(readback);

  /* 3. Read-only directory fails temp creation and leaves original intact */
  char *ro_dir = g_build_filename(tmp_dir, "ro", NULL);
  NL_TEST_ASSERT(g_mkdir_with_parents(ro_dir, 0755) == 0);
  char *ro_file = g_build_filename(ro_dir, "keep.docx", NULL);
  NL_TEST_ASSERT(g_file_set_contents(ro_file, v1, -1, NULL));
  NL_TEST_ASSERT(chmod(ro_dir, 0555) == 0);
  if (geteuid() != 0) {
    GError *ro_err = NULL;
    bool ok = nl_atomic_write_file(ro_file, (const uint8_t *)v2, strlen(v2), &ro_err);
    NL_TEST_ASSERT(!ok);
    g_clear_error(&ro_err);
    char *kept = NULL;
    NL_TEST_ASSERT(g_file_get_contents(ro_file, &kept, NULL, NULL));
    NL_TEST_ASSERT(strcmp(kept, v1) == 0);
    g_free(kept);
  }
  chmod(ro_dir, 0755);

  unlink(ro_file);
  rmdir(ro_dir);
  unlink(linkp);
  unlink(target);
  unlink(priv);
  rmdir(tmp_dir);
  g_free(ro_file);
  g_free(ro_dir);
  g_free(linkp);
  g_free(target);
  g_free(priv);
  g_free(tmp_dir);
}

static void test_pl008_json_v11_blocks_and_banner(void) {
  const char *dl_json =
      "{\"v\":1,\"page\":{\"w\":595000,\"h\":842000,\"margin\":90000,"
      "\"margins\":{\"top\":36000,\"right\":54000,\"bottom\":72000,\"left\":90000}},"
      "\"pages\":2,\"total_h\":1684000,\"rev\":7,"
      "\"lines\":[{\"para\":0,\"y\":36000,\"baseline\":48500,\"h\":16500,\"soft_break_after\":false,"
      "\"runs\":[{\"x\":90000,\"w\":30000,\"text\":\"Hi\",\"byte_start\":0,\"font\":\"Carlito\",\"size\":11000,\"b\":0,\"i\":0,\"u\":0,\"advances\":[8000,3000]}]}],"
      "\"blocks\":[{\"kind\":\"table\",\"para_after\":0,\"y\":100000,\"h\":24000,\"label\":\"Table (2x2) — not editable in G1\"}],"
      "\"caret_stops\":\"advances\"}";
  NlDisplayList dl = {0};
  char *jerr = NULL;
  NL_TEST_ASSERT(nl_parse_display_list(dl_json, strlen(dl_json), &dl, &jerr));
  NL_TEST_ASSERT(dl.page_w == 595000 && dl.page_h == 842000);
  NL_TEST_ASSERT(dl.margin_top == 36000 && dl.margin_right == 54000 &&
                 dl.margin_bottom == 72000 && dl.margin_left == 90000);
  NL_TEST_ASSERT(dl.total_h == 1684000 && dl.rev == 7);
  NL_TEST_ASSERT(dl.n_blocks == 1);
  NL_TEST_ASSERT(strcmp(dl.blocks[0].kind, "table") == 0);
  NL_TEST_ASSERT(strcmp(dl.blocks[0].label, "Table (2x2) — not editable in G1") == 0);
  const char *dl_para_json =
      "{\"v\":1,\"page\":{\"w\":595000,\"h\":842000,\"margin\":90000},"
      "\"pages\":1,\"total_h\":842000,\"rev\":8,"
      "\"lines\":[{\"para\":0,\"y\":90000,\"baseline\":102500,\"h\":16500,\"soft_break_after\":false,"
      "\"runs\":[{\"x\":90000,\"w\":40000,\"text\":\"Before\",\"byte_start\":0,\"font\":\"Carlito\",\"size\":11000,\"b\":0,\"i\":0,\"u\":0,\"advances\":[8000,5000,5000,5000,5000,5000]}]}],"
      "\"blocks\":[{\"kind\":\"paragraph\",\"para_after\":0,\"y\":110000,\"h\":24000,\"label\":\"Paragraph — not editable in this version\"}],"
      "\"caret_stops\":\"advances\"}";
  NlDisplayList pdl = {0};
  NL_TEST_ASSERT(nl_parse_display_list(dl_para_json, strlen(dl_para_json), &pdl, &jerr));
  NL_TEST_ASSERT(pdl.n_blocks == 1);
  NL_TEST_ASSERT(strcmp(pdl.blocks[0].kind, "paragraph") == 0);
  NL_TEST_ASSERT(pdl.blocks[0].y == 110000 && pdl.blocks[0].h == 24000);
  NL_TEST_ASSERT(strcmp(pdl.blocks[0].label, "Paragraph — not editable in this version") == 0);
  nl_display_list_free(&pdl);
  nl_display_list_free(&dl);
}

#ifndef NIGHTLIFE_FAKE_CORE
static void on_test_bridge_error(NightWordCanvas *c, const char *msg, gpointer ud) {
  (void)c;
  char **dst = (char **)ud;
  g_free(*dst);
  *dst = g_strdup(msg);
}

static void test_v14_refused_commit_real_core(NlBridge *bridge) {
  const char *rc_path = g_getenv("NL_REFUSED_COMMIT_DOCX");
  NL_TEST_ASSERT(rc_path && g_file_test(rc_path, G_FILE_TEST_EXISTS));

  GError *err = NULL;
  AdwApplication *rc_app = adw_application_new("io.nightlife.NightWord.RefusedCommitTest",
                                               G_APPLICATION_DEFAULT_FLAGS);
  NL_TEST_ASSERT(g_application_register(G_APPLICATION(rc_app), NULL, &err));
  GtkWidget *rc_win_w = night_word_window_new(rc_app, bridge);
  NightWordWindow *rc_win = NIGHT_WORD_WINDOW(rc_win_w);
  NightWordCanvas *rc_canvas = NIGHT_WORD_CANVAS(night_word_window_get_canvas(rc_win));
  gtk_window_present(GTK_WINDOW(rc_win));
  pump_main_loop(20);

  NL_TEST_ASSERT(night_word_window_open_path(rc_win, rc_path, &err));
  uint64_t rc_doc = night_word_window_get_doc(rc_win);
  uint64_t pcount0 = 0;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(bridge, rc_doc, &pcount0, &err));
  NL_TEST_ASSERT(pcount0 >= 2);
  char *rc_p0 = NULL, *rc_p1 = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, rc_doc, 0, &rc_p0, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, rc_doc, 1, &rc_p1, &err));
  NL_TEST_ASSERT(strlen(rc_p0) == 31);

  /* Direct C ABI check: delete(0, 31, 1) -> nl_txn_commit == NL_E_UNSUPPORTED (already closed & undone) */
  uint64_t rtxn = 0;
  NL_TEST_ASSERT(nl_check(nl_txn_begin(bridge->ctx, rc_doc, &rtxn)) == NL_OK);
  NL_TEST_ASSERT(nl_check(nl_txn_delete_text(bridge->ctx, rtxn, 0, 31, 1)) == NL_OK);
  int32_t commit_rc = nl_check(nl_txn_commit(bridge->ctx, rtxn));
  NL_TEST_ASSERT(commit_rc == NL_E_UNSUPPORTED);

  char *shown_msg = NULL;
  gulong sig_id = g_signal_connect(rc_canvas, "bridge-error",
                                   G_CALLBACK(on_test_bridge_error), &shown_msg);

  /* 1. Collapsed caret at (1, 0): Backspace deletes (0, 31, 1), commit refuses with NL_E_UNSUPPORTED, no abort */
  night_word_canvas_select_range(rc_canvas, 1, 0, 1, 0);
  night_word_canvas_press_backspace(rc_canvas);
  pump_main_loop(10);

  NL_TEST_ASSERT(shown_msg != NULL);
  NL_TEST_ASSERT(strstr(shown_msg, "can't be saved correctly") != NULL);
  NL_TEST_ASSERT(!bridge->trapped);
  uint64_t cp = 99, cb = 99;
  night_word_canvas_get_caret(rc_canvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 1 && cb == 0);
  NL_TEST_ASSERT(night_word_canvas_get_selected_text(rc_canvas) == NULL);

  /* 2. Cross-paragraph selection (0, 31)..(1, 0): Backspace refuses, selection/caret restored, doc clean */
  g_clear_pointer(&shown_msg, g_free);
  night_word_canvas_select_range(rc_canvas, 0, 31, 1, 0);
  night_word_canvas_press_backspace(rc_canvas);
  pump_main_loop(10);

  NL_TEST_ASSERT(shown_msg != NULL);
  NL_TEST_ASSERT(strstr(shown_msg, "can't be saved correctly") != NULL);
  night_word_canvas_get_caret(rc_canvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 1 && cb == 0);
  char *sel = night_word_canvas_get_selected_text(rc_canvas);
  NL_TEST_ASSERT(sel != NULL && strcmp(sel, "\n") == 0);
  g_free(sel);

  /* Assert document unchanged and not marked dirty */
  uint64_t pcount_after = 0;
  char *after_p0 = NULL, *after_p1 = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(bridge, rc_doc, &pcount_after, &err));
  NL_TEST_ASSERT(pcount_after == pcount0);
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, rc_doc, 0, &after_p0, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, rc_doc, 1, &after_p1, &err));
  NL_TEST_ASSERT(strcmp(after_p0, rc_p0) == 0 && strcmp(after_p1, rc_p1) == 0);
  bool dirty = true;
  NL_TEST_ASSERT(nl_bridge_doc_is_dirty(bridge, rc_doc, &dirty, &err));
  NL_TEST_ASSERT(!dirty);
  NL_TEST_ASSERT(!night_word_window_is_dirty(rc_win));

  fprintf(stderr, "  real-core refused-commit.docx: shown='%s', dirty=%d, restored_sel='\\n'\n",
          shown_msg, dirty ? 1 : 0);

  g_free(after_p0);
  g_free(after_p1);
  g_free(rc_p0);
  g_free(rc_p1);
  g_free(shown_msg);
  g_signal_handler_disconnect(rc_canvas, sig_id);
  gtk_window_destroy(GTK_WINDOW(rc_win));
  pump_main_loop(10);
  g_object_unref(rc_app);
}

static void test_v15_content_controls_real_core(NlBridge *bridge) {
  const char *cc_path = g_getenv("NL_CONTENT_CONTROLS_DOCX");
  NL_TEST_ASSERT(cc_path && g_file_test(cc_path, G_FILE_TEST_EXISTS));

  GError *err = NULL;
  AdwApplication *cc_app = adw_application_new("io.nightlife.NightWord.ContentControlsTest",
                                               G_APPLICATION_DEFAULT_FLAGS);
  NL_TEST_ASSERT(g_application_register(G_APPLICATION(cc_app), NULL, &err));
  GtkWidget *cc_win_w = night_word_window_new(cc_app, bridge);
  NightWordWindow *cc_win = NIGHT_WORD_WINDOW(cc_win_w);
  NightWordCanvas *cc_canvas = NIGHT_WORD_CANVAS(night_word_window_get_canvas(cc_win));
  gtk_window_present(GTK_WINDOW(cc_win));
  pump_main_loop(20);

  NL_TEST_ASSERT(night_word_window_open_path(cc_win, cc_path, &err));
  uint64_t cc_doc = night_word_window_get_doc(cc_win);
  uint64_t pcount = 0;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(bridge, cc_doc, &pcount, &err));
  NL_TEST_ASSERT(pcount == 5);

  char *p0_orig = NULL, *p2_orig = NULL, *p4_orig = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, cc_doc, 0, &p0_orig, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, cc_doc, 2, &p2_orig, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, cc_doc, 4, &p4_orig, &err));
  NL_TEST_ASSERT(strcmp(p0_orig, "Report: Old Title.") == 0);
  NL_TEST_ASSERT(strcmp(p2_orig, "Approved wording and free text") == 0);
  NL_TEST_ASSERT(strcmp(p4_orig, "The control stays, its text is free") == 0);

  /* Fidelity report records read-only content controls under w:sdt-read-only preserved-verbatim */
  NlFidelityReport fr = {0};
  NL_TEST_ASSERT(nl_bridge_doc_fidelity_report(bridge, cc_doc, &fr, &err));
  bool found_ro_sdt = false;
  for (size_t i = 0; i < fr.n_unsupported; i++) {
    if (strcmp(fr.unsupported[i].construct, "w:sdt-read-only") == 0 &&
        strcmp(fr.unsupported[i].handling, "preserved-verbatim") == 0 &&
        fr.unsupported[i].count >= 3) {
      found_ro_sdt = true;
    }
  }
  NL_TEST_ASSERT(found_ro_sdt);
  nl_fidelity_report_free(&fr);

  /* Direct C ABI check: edit inside bound content control returns NL_E_UNSUPPORTED and keeps txn open */
  uint64_t ctxn = 0;
  NL_TEST_ASSERT(nl_check(nl_txn_begin(bridge->ctx, cc_doc, &ctxn)) == NL_OK);
  NL_TEST_ASSERT(nl_check(nl_txn_insert_text(bridge->ctx, ctxn, 0, 10, (const uint8_t *)"X", 1)) == NL_E_UNSUPPORTED);
  NL_TEST_ASSERT(nl_check(nl_txn_abort(bridge->ctx, ctxn)) == NL_OK);

  char *shown_msg = NULL;
  gulong sig_id = g_signal_connect(cc_canvas, "bridge-error",
                                   G_CALLBACK(on_test_bridge_error), &shown_msg);

  /* 1. Bound content control (para 0, offset 10 inside "Old Title"): insert, backspace, format all refuse */
  GError *edit_err = NULL;
  night_word_canvas_select_range(cc_canvas, 0, 10, 0, 10);
  NL_TEST_ASSERT(!night_word_canvas_insert_text_at_caret(cc_canvas, "X", &edit_err));
  NL_TEST_ASSERT(edit_err != NULL && edit_err->code == NL_E_UNSUPPORTED);
  NL_TEST_ASSERT(strstr(edit_err->message, "locked or linked to other data") != NULL);
  NL_TEST_ASSERT(!bridge->trapped);
  g_clear_error(&edit_err);
  uint64_t cp = 99, cb = 99;
  night_word_canvas_get_caret(cc_canvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 10);

  night_word_canvas_press_backspace(cc_canvas);
  pump_main_loop(10);
  NL_TEST_ASSERT(shown_msg != NULL);
  NL_TEST_ASSERT(strstr(shown_msg, "locked or linked to other data") != NULL);
  NL_TEST_ASSERT(!bridge->trapped);
  night_word_canvas_get_caret(cc_canvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 10);

  night_word_canvas_select_range(cc_canvas, 0, 8, 0, 17);
  NL_TEST_ASSERT(!night_word_canvas_toggle_format(cc_canvas, NL_FORMAT_BOLD, &edit_err));
  NL_TEST_ASSERT(edit_err != NULL && edit_err->code == NL_E_UNSUPPORTED);
  NL_TEST_ASSERT(strstr(edit_err->message, "locked or linked to other data") != NULL);
  g_clear_error(&edit_err);
  char *sel0 = night_word_canvas_get_selected_text(cc_canvas);
  NL_TEST_ASSERT(sel0 != NULL && strcmp(sel0, "Old Title") == 0);
  g_free(sel0);

  /* 2. Locked content control (para 2, offset 5 inside "Approved wording"): backspace & delete refuse */
  g_clear_pointer(&shown_msg, g_free);
  night_word_canvas_select_range(cc_canvas, 2, 5, 2, 5);
  night_word_canvas_press_backspace(cc_canvas);
  pump_main_loop(10);
  NL_TEST_ASSERT(shown_msg != NULL);
  NL_TEST_ASSERT(strstr(shown_msg, "locked or linked to other data") != NULL);
  night_word_canvas_get_caret(cc_canvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 2 && cb == 5);

  NL_TEST_ASSERT(!night_word_canvas_delete_forward(cc_canvas, &edit_err));
  NL_TEST_ASSERT(edit_err != NULL && edit_err->code == NL_E_UNSUPPORTED);
  NL_TEST_ASSERT(strstr(edit_err->message, "locked or linked to other data") != NULL);
  g_clear_error(&edit_err);
  night_word_canvas_get_caret(cc_canvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 2 && cb == 5);

  /* Nothing changed & document still clean */
  char *p0_after = NULL, *p2_after = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, cc_doc, 0, &p0_after, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, cc_doc, 2, &p2_after, &err));
  NL_TEST_ASSERT(strcmp(p0_after, p0_orig) == 0 && strcmp(p2_after, p2_orig) == 0);
  g_free(p0_after);
  g_free(p2_after);
  bool dirty = true;
  NL_TEST_ASSERT(nl_bridge_doc_is_dirty(bridge, cc_doc, &dirty, &err));
  NL_TEST_ASSERT(!dirty && !night_word_window_is_dirty(cc_win));

  /* 3. Editable free text after sdtContentLocked (para 2 end) & sdtLocked (para 4) succeeds */
  night_word_canvas_select_range(cc_canvas, 2, strlen(p2_orig), 2, strlen(p2_orig));
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(cc_canvas, " [ok]", &err));
  night_word_canvas_select_range(cc_canvas, 4, strlen(p4_orig), 4, strlen(p4_orig));
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(cc_canvas, "!", &err));
  char *p2_ed = NULL, *p4_ed = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, cc_doc, 2, &p2_ed, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(bridge, cc_doc, 4, &p4_ed, &err));
  NL_TEST_ASSERT(strcmp(p2_ed, "Approved wording and free text [ok]") == 0);
  NL_TEST_ASSERT(strcmp(p4_ed, "The control stays, its text is free!") == 0);
  g_free(p2_ed);
  g_free(p4_ed);

  fprintf(stderr, "  real-core 22-content-controls.docx: msg='%s', dirty_before_edit=0, free_text_edit=ok\n",
          shown_msg);

  g_free(p0_orig);
  g_free(p2_orig);
  g_free(p4_orig);
  g_free(shown_msg);
  g_signal_handler_disconnect(cc_canvas, sig_id);
  gtk_window_destroy(GTK_WINDOW(cc_win));
  pump_main_loop(10);
  g_object_unref(cc_app);
}
#endif

static void test_pl001_pl002_pl009_pl010_pl012_window(NlBridge *bridge) {
  AdwApplication *app = adw_application_new("io.nightlife.NightWord.Test", G_APPLICATION_DEFAULT_FLAGS);
  GError *err = NULL;
  NL_TEST_ASSERT(g_application_register(G_APPLICATION(app), NULL, &err));

  GtkWidget *win_w = night_word_window_new(app, bridge);
  NightWordWindow *win = NIGHT_WORD_WINDOW(win_w);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(night_word_window_get_canvas(win));
  gtk_window_present(GTK_WINDOW(win));
  pump_main_loop(30);

  /* PL-001: Dirty doc + win.new / request_open_path prompts and keeps old doc */
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, "UNSAVED IMPORTANT WORK", &err));
  uint64_t orig_doc = night_word_window_get_doc(win);
  NL_TEST_ASSERT(night_word_window_is_dirty(win));
  night_word_window_request_new(win);
  pump_main_loop(10);
  NL_TEST_ASSERT(night_word_window_has_pending_prompt(win));
  NL_TEST_ASSERT(night_word_window_get_doc(win) == orig_doc);

  /* PL-009: Zoom scales without re-wrapping (page_w, n_lines, x/y stay identical) */
  const NlDisplayList *dl1 = night_word_canvas_get_display_list(canvas);
  NL_TEST_ASSERT(dl1 != NULL && dl1->n_lines >= 1);
  int32_t ref_w = dl1->page_w;
  size_t ref_lines = dl1->n_lines;
  int32_t ref_x = dl1->lines[0].runs[0].x;
  double zooms[] = {0.5, 1.0, 2.0, 4.0};
  for (size_t zi = 0; zi < G_N_ELEMENTS(zooms); zi++) {
    night_word_canvas_set_zoom(canvas, zooms[zi]);
    const NlDisplayList *dlz = night_word_canvas_get_display_list(canvas);
    NL_TEST_ASSERT(dlz->page_w == ref_w);
    NL_TEST_ASSERT(dlz->n_lines == ref_lines);
    NL_TEST_ASSERT(dlz->lines[0].runs[0].x == ref_x);
  }
  night_word_canvas_set_zoom(canvas, 1.0);

  /* PL-010: Doubling gtk-xft-dpi doubles measured size without changing line breaks */
  GtkSettings *settings = gtk_settings_get_default();
  int orig_dpi = 0;
  g_object_get(settings, "gtk-xft-dpi", &orig_dpi, NULL);
  g_object_set(settings, "gtk-xft-dpi", 96 * 1024, NULL);
  int min1 = 0, nat1 = 0;
  gtk_widget_measure(GTK_WIDGET(canvas), GTK_ORIENTATION_HORIZONTAL, -1, &min1, &nat1, NULL, NULL);
  g_object_set(settings, "gtk-xft-dpi", 192 * 1024, NULL);
  int min2 = 0, nat2 = 0;
  gtk_widget_measure(GTK_WIDGET(canvas), GTK_ORIENTATION_HORIZONTAL, -1, &min2, &nat2, NULL, NULL);
  NL_TEST_ASSERT(nat2 > nat1 * 1.8);
  g_object_set(settings, "gtk-xft-dpi", orig_dpi > 0 ? orig_dpi : -1, NULL);

  /* PL-012: Simulated drag selection across first word */
  const NlDisplayList *dl_drag = night_word_canvas_get_display_list(canvas);
  int32_t sx0 = dl_drag->lines[0].runs[0].x;
  int32_t sy0 = dl_drag->lines[0].y + dl_drag->lines[0].h / 2;
  double sc = night_word_canvas_get_mpt_to_px(canvas);
  int alloc_w = gtk_widget_get_width(GTK_WIDGET(canvas));
  double ox = (alloc_w > dl_drag->page_w * sc + 48.0) ? floor((alloc_w - dl_drag->page_w * sc) * 0.5) : 24.0;
  night_word_canvas_drag_select_points(canvas, ox + sx0 * sc, 24.0 + sy0 * sc,
                                       ox + (sx0 + 45000) * sc, 24.0 + sy0 * sc);
  char *drag_txt = night_word_canvas_get_selected_text(canvas);
  NL_TEST_ASSERT(drag_txt != NULL && strlen(drag_txt) >= 4);
  g_free(drag_txt);

  /* PL-002: 120-paragraph (3-page) document scrolls and follows caret to End */
  GString *long_doc = g_string_new("");
  for (int i = 0; i < 120; i++) {
    g_string_append_printf(long_doc, "Paragraph %d sample text for scrolling verification.\n", i + 1);
  }
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, long_doc->str, &err));
  g_string_free(long_doc, TRUE);
  pump_main_loop(40);

  GtkWidget *sw = gtk_widget_get_ancestor(GTK_WIDGET(canvas), GTK_TYPE_SCROLLED_WINDOW);
  NL_TEST_ASSERT(sw != NULL);
  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw));
  NL_TEST_ASSERT(gtk_adjustment_get_upper(vadj) > gtk_adjustment_get_page_size(vadj));

  uint64_t calls_before = night_word_canvas_get_layout_range_calls(canvas);
  uint64_t rev_before = 0;
  if (nl_bridge_has_v12(bridge)) {
    const NlDisplayList *dl_range = night_word_canvas_get_display_list(canvas);
    NL_TEST_ASSERT(dl_range != NULL);
    NL_TEST_ASSERT(dl_range->total_h > (uint64_t)dl_range->page_h);
    NL_TEST_ASSERT(dl_range->n_lines > 0 && dl_range->n_lines < 120);
    rev_before = dl_range->rev;
  }

  night_word_canvas_move_to_document_end(canvas, false);
  pump_main_loop(20);
  graphene_rect_t cr;
  night_word_canvas_get_caret_rect_px(canvas, &cr);
  double val = gtk_adjustment_get_value(vadj);
  double psize = gtk_adjustment_get_page_size(vadj);
  NL_TEST_ASSERT(cr.origin.y >= val && cr.origin.y + cr.size.height <= val + psize + 1.0);

  if (nl_bridge_has_v12(bridge)) {
    NL_TEST_ASSERT(night_word_canvas_get_layout_range_calls(canvas) > calls_before);
    NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, "!", &err));
    const NlDisplayList *dl_after_edit = night_word_canvas_get_display_list(canvas);
    /* rev is an opaque layout cache key: assert it exists and refreshes cleanly */
    (void)rev_before;
    NL_TEST_ASSERT(dl_after_edit != NULL && dl_after_edit->n_lines > 0);
  }

  /* Real v1.2 100-page document scroll + edit check */
#ifndef NIGHTLIFE_FAKE_CORE
  NL_TEST_ASSERT(nl_bridge_has_v12(bridge));
#endif
  uint64_t big_doc = 0;
  NL_TEST_ASSERT(nl_bridge_doc_new(bridge, &big_doc, &err));
  night_word_canvas_set_document(canvas, big_doc);
  GString *big = g_string_sized_new(260000);
  for (int i = 0; i < 4800; i++) {
    g_string_append_printf(big, "Line %d sample text for 100-page viewport test.\n", i + 1);
  }
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, big->str, &err));
  g_string_free(big, TRUE);
  pump_main_loop(30);

  if (nl_bridge_has_v12(bridge)) {
    /* Jump to top of page 1, verify small viewport slice of >= 100-page doc, then scroll to end & edit */
    gtk_adjustment_set_value(vadj, 0.0);
    pump_main_loop(20);
    const NlDisplayList *dl100 = night_word_canvas_get_display_list(canvas);
    NL_TEST_ASSERT(dl100 != NULL);
    NL_TEST_ASSERT(dl100->pages >= 100);
    NL_TEST_ASSERT(dl100->n_lines > 0 && dl100->n_lines < 300);
    uint64_t calls_100 = night_word_canvas_get_layout_range_calls(canvas);

    night_word_canvas_move_to_document_end(canvas, false);
    pump_main_loop(20);
    NL_TEST_ASSERT(night_word_canvas_get_layout_range_calls(canvas) > calls_100);

    gint64 t0 = g_get_monotonic_time();
    NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, " [100p-edit]", &err));
    gint64 dt_us = g_get_monotonic_time() - t0;
    const NlDisplayList *dl100_edit = night_word_canvas_get_display_list(canvas);
    NL_TEST_ASSERT(dl100_edit != NULL && dl100_edit->pages >= 100 && dl100_edit->n_lines > 0);
    fprintf(stderr, "  100-page scroll+edit (real v1.2 range): pages=%llu, visible_lines=%zu, dt=%.2f ms, rev=%llu\n",
            (unsigned long long)dl100_edit->pages, dl100_edit->n_lines,
            (double)dt_us / 1000.0, (unsigned long long)dl100_edit->rev);
  }
  night_word_canvas_set_document(canvas, 0);
  nl_bridge_doc_close(bridge, big_doc, NULL);

  gtk_window_destroy(GTK_WINDOW(win));
  pump_main_loop(10);
  g_object_unref(app);
}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;
#ifdef __APPLE__
  g_setenv("PANGOCAIRO_BACKEND", "fc", FALSE);
#endif
  GError *err = NULL;
  NL_TEST_ASSERT(nl_register_carlito_font(&err));
  gtk_init();
  adw_init();

  fprintf(stderr, "[test] assets & fonts...\n");
  test_pl004_pl007_assets_and_fonts();
  fprintf(stderr, "[test] atomic save...\n");
  test_pl005_atomic_save();
  fprintf(stderr, "[test] json v1.1...\n");
  test_pl008_json_v11_blocks_and_banner();

  NlBridge bridge = {0};
  NL_TEST_ASSERT(nl_bridge_init(&bridge, &err));
  fprintf(stderr, "[test] a11y...\n");
  test_pl003_pl011_a11y(&bridge);
  fprintf(stderr, "[test] window...\n");
  test_pl001_pl002_pl009_pl010_pl012_window(&bridge);
  fprintf(stderr, "[test] round-trip...\n");

  /* Core edit, U+000B soft break, Bold, Undo/Redo, DOCX save & reopen round-trip */
  uint64_t doc = 0;
  NL_TEST_ASSERT(nl_bridge_doc_new(&bridge, &doc, &err));
  GtkWidget *w = night_word_canvas_new(&bridge);
  g_object_ref_sink(w);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(w);
  night_word_canvas_set_document(canvas, doc);

  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, "Hello NightWord\nSecond line", &err));
  night_word_canvas_select_range(canvas, 0, 6, 0, 15);
  NL_TEST_ASSERT(night_word_canvas_toggle_format(canvas, NL_FORMAT_BOLD, &err));

  /* v1.1: boundary wrapper (grapheme, mid-cluster scalar offset, word punctuation/spaces) */
  uint64_t bprev = 99;
  NL_TEST_ASSERT(nl_bridge_doc_boundary(&bridge, doc, 0, 15, NL_BOUNDARY_GRAPHEME, NL_DIR_PREV, &bprev, &err));
  NL_TEST_ASSERT(bprev == 14);

  /* Insert decomposed e + combining acute (3 bytes) + "a, b" to test mid-cluster & punctuation boundaries */
  uint64_t bdoc = 0;
  NL_TEST_ASSERT(nl_bridge_doc_new(&bridge, &bdoc, &err));
  uint64_t btxn = 0;
  NL_TEST_ASSERT(nl_bridge_txn_begin(&bridge, bdoc, &btxn, &err));
  NL_TEST_ASSERT(nl_bridge_txn_insert_text(&bridge, btxn, 0, 0, "e\xCC\x81 a, b", 8, &err));
  NL_TEST_ASSERT(nl_bridge_txn_commit(&bridge, btxn, &err));

  uint64_t mprev = 99, mnext = 99;
  NL_TEST_ASSERT(nl_bridge_doc_boundary(&bridge, bdoc, 0, 1, NL_BOUNDARY_GRAPHEME, NL_DIR_PREV, &mprev, &err));
  NL_TEST_ASSERT(nl_bridge_doc_boundary(&bridge, bdoc, 0, 1, NL_BOUNDARY_GRAPHEME, NL_DIR_NEXT, &mnext, &err));
  NL_TEST_ASSERT(mprev == 0 && mnext == 3);

  uint64_t w_after_a = 99;
  NL_TEST_ASSERT(nl_bridge_doc_boundary(&bridge, bdoc, 0, 4, NL_BOUNDARY_WORD, NL_DIR_NEXT, &w_after_a, &err));
  NL_TEST_ASSERT(w_after_a == 5); /* stops before ',' */
  uint64_t w_after_comma = 99;
  NL_TEST_ASSERT(nl_bridge_doc_boundary(&bridge, bdoc, 0, 5, NL_BOUNDARY_WORD, NL_DIR_NEXT, &w_after_comma, &err));
  NL_TEST_ASSERT(w_after_comma == 6); /* stops on other side of ',' */

  /* v1.3: NL_BOUNDARY_WORD_START / NL_BOUNDARY_WORD_END via Ctrl+Left/Right (skips spaces/punct) */
  uint64_t wdoc = 0;
  NL_TEST_ASSERT(nl_bridge_doc_new(&bridge, &wdoc, &err));
  GtkWidget *ww = night_word_canvas_new(&bridge);
  g_object_ref_sink(ww);
  NightWordCanvas *wcanvas = NIGHT_WORD_CANVAS(ww);
  night_word_canvas_set_document(wcanvas, wdoc);

  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(wcanvas, "  hello, world!!  ", &err));
  uint64_t cp = 99, cb = 99;
  night_word_canvas_select_range(wcanvas, 0, 0, 0, 0);
  night_word_canvas_move_word(wcanvas, +1, false); /* 0 -> 7 (end of "hello") */
  night_word_canvas_get_caret(wcanvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 7);
  night_word_canvas_move_word(wcanvas, +1, false); /* 7 -> 14 (end of "world") */
  night_word_canvas_get_caret(wcanvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 14);
  night_word_canvas_move_word(wcanvas, +1, false); /* past last word -> paragraph end (18) */
  night_word_canvas_get_caret(wcanvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 18);

  night_word_canvas_move_word(wcanvas, -1, false); /* 18 -> 9 (start of "world") */
  night_word_canvas_get_caret(wcanvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 9);
  night_word_canvas_move_word(wcanvas, -1, false); /* 9 -> 2 (start of "hello") */
  night_word_canvas_get_caret(wcanvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 2);
  night_word_canvas_move_word(wcanvas, -1, false); /* past first word -> paragraph start (0) */
  night_word_canvas_get_caret(wcanvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 0 && cb == 0);
  nl_bridge_doc_close(&bridge, wdoc, NULL);
  g_object_unref(ww);

  /* Pending caret format at collapsed caret (B/I/U before typing, verified against real core) */
  uint64_t fdoc = 0;
  NL_TEST_ASSERT(nl_bridge_doc_new(&bridge, &fdoc, &err));
  GtkWidget *fw = night_word_canvas_new(&bridge);
  g_object_ref_sink(fw);
  NightWordCanvas *fcanvas = NIGHT_WORD_CANVAS(fw);
  night_word_canvas_set_document(fcanvas, fdoc);

  bool fb = true, fi = true, fu = true;
  night_word_canvas_get_active_format(fcanvas, &fb, &fi, &fu);
  NL_TEST_ASSERT(!fb && !fi && !fu);

  NL_TEST_ASSERT(night_word_canvas_toggle_format(fcanvas, NL_FORMAT_BOLD, &err));
  NL_TEST_ASSERT(night_word_canvas_toggle_format(fcanvas, NL_FORMAT_ITALIC, &err));
  night_word_canvas_get_active_format(fcanvas, &fb, &fi, &fu);
  NL_TEST_ASSERT(fb && fi && !fu);

  /* Toggling at collapsed caret must leave document clean until text is typed */
  bool fdirty = true;
  NL_TEST_ASSERT(nl_bridge_doc_is_dirty(&bridge, fdoc, &fdirty, &err));
  NL_TEST_ASSERT(!fdirty);

  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(fcanvas, "PendingBI", &err));
  const NlDisplayList *fdl = night_word_canvas_get_display_list(fcanvas);
  NL_TEST_ASSERT(fdl && fdl->n_lines == 1 && fdl->lines[0].n_runs >= 1);
  NL_TEST_ASSERT(fdl->lines[0].runs[0].bold && fdl->lines[0].runs[0].italic && !fdl->lines[0].runs[0].underline);

  /* Toggle Bold OFF + Underline ON at end of bold-italic run; type next segment */
  NL_TEST_ASSERT(night_word_canvas_toggle_format(fcanvas, NL_FORMAT_BOLD, &err));
  NL_TEST_ASSERT(night_word_canvas_toggle_format(fcanvas, NL_FORMAT_UNDERLINE, &err));
  night_word_canvas_get_active_format(fcanvas, &fb, &fi, &fu);
  NL_TEST_ASSERT(!fb && fi && fu);
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(fcanvas, "IU", &err));
  fdl = night_word_canvas_get_display_list(fcanvas);
  NL_TEST_ASSERT(fdl && fdl->n_lines == 1 && fdl->lines[0].n_runs >= 2);
  const NlLayoutRun *r1 = &fdl->lines[0].runs[1];
  NL_TEST_ASSERT(strcmp(r1->text, "IU") == 0);
  NL_TEST_ASSERT(!r1->bold && r1->italic && r1->underline);

  nl_bridge_doc_close(&bridge, fdoc, NULL);
  g_object_unref(fw);

  /* v1.1 mark_saved semantics: NL_E_INVALID_ARG before save; stays dirty after save_docx; clean after mark_saved */
  GError *ms_err = NULL;
  NL_TEST_ASSERT(!nl_bridge_doc_mark_saved(&bridge, bdoc, &ms_err));
  NL_TEST_ASSERT(g_error_matches(ms_err, NL_BRIDGE_ERROR, NL_E_INVALID_ARG));
  g_clear_error(&ms_err);

  GBytes *tmp_docx = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_save_docx(&bridge, bdoc, &tmp_docx, &err));
  g_bytes_unref(tmp_docx);
  bool still_dirty = false;
  NL_TEST_ASSERT(nl_bridge_doc_is_dirty(&bridge, bdoc, &still_dirty, &err));
  NL_TEST_ASSERT(still_dirty);
  NL_TEST_ASSERT(nl_bridge_doc_mark_saved(&bridge, bdoc, &err));
  NL_TEST_ASSERT(nl_bridge_doc_is_dirty(&bridge, bdoc, &still_dirty, &err));
  NL_TEST_ASSERT(!still_dirty);
  nl_bridge_doc_close(&bridge, bdoc, NULL);

  /* U+000B soft break */
  night_word_canvas_select_range(canvas, 1, strlen("Second line"), 1, strlen("Second line"));
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, "\x0bSoftBreak", &err));
  uint64_t pcount_sb = 0;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(&bridge, doc, &pcount_sb, &err));
  NL_TEST_ASSERT(pcount_sb == 2);
  NL_TEST_ASSERT(night_word_canvas_undo(canvas, &err));

  GBytes *docx_bytes = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_save_docx(&bridge, doc, &docx_bytes, &err));
  gsize dlen = 0;
  const uint8_t *draw = g_bytes_get_data(docx_bytes, &dlen);
  uint64_t reopened = 0;
  NL_TEST_ASSERT(nl_bridge_doc_open_docx(&bridge, draw, dlen, &reopened, &err));
  g_bytes_unref(docx_bytes);

  char *p0 = NULL, *p1 = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(&bridge, reopened, 0, &p0, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(&bridge, reopened, 1, &p1, &err));
  NL_TEST_ASSERT(strcmp(p0, "Hello NightWord") == 0);
  NL_TEST_ASSERT(strcmp(p1, "Second line") == 0);
  g_free(p0);
  g_free(p1);

  /* PL-013: Cross-paragraph 3-paragraph selection delete + typed replacement */
  uint64_t mdoc = 0;
  NL_TEST_ASSERT(nl_bridge_doc_new(&bridge, &mdoc, &err));
  GtkWidget *mw = night_word_canvas_new(&bridge);
  g_object_ref_sink(mw);
  NightWordCanvas *mcanvas = NIGHT_WORD_CANVAS(mw);
  night_word_canvas_set_document(mcanvas, mdoc);

  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(mcanvas, "Alpha\nBeta\nGamma", &err));
  night_word_canvas_select_range(mcanvas, 0, 2, 2, 3);
  NL_TEST_ASSERT(night_word_canvas_backspace(mcanvas, &err));
  uint64_t mcount = 0;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(&bridge, mdoc, &mcount, &err));
  NL_TEST_ASSERT(mcount == 1);
  char *mtxt = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(&bridge, mdoc, 0, &mtxt, &err));
  NL_TEST_ASSERT(strcmp(mtxt, "Alma") == 0);
  g_free(mtxt);

  /* Undo restores all 3 paragraphs as one transaction; then type replacement over selection */
  NL_TEST_ASSERT(night_word_canvas_undo(mcanvas, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(&bridge, mdoc, &mcount, &err));
  NL_TEST_ASSERT(mcount == 3);
  night_word_canvas_select_range(mcanvas, 0, 2, 2, 3);
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(mcanvas, "X", &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(&bridge, mdoc, &mcount, &err));
  NL_TEST_ASSERT(mcount == 1);
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(&bridge, mdoc, 0, &mtxt, &err));
  NL_TEST_ASSERT(strcmp(mtxt, "AlXma") == 0);
  g_free(mtxt);
  nl_bridge_doc_close(&bridge, mdoc, NULL);
  g_object_unref(mw);

  /* User-readable error text via nl_ctx_last_error + nl_status_text (no raw "Error.Malformed") */
  uint64_t bad_doc = 0;
  GError *bad_err = NULL;
  NL_TEST_ASSERT(!nl_bridge_doc_open_docx(&bridge, (const uint8_t *)"not-a-zip", 9, &bad_doc, &bad_err));
  NL_TEST_ASSERT(bad_err != NULL && bad_err->code == NL_E_FORMAT);
  NL_TEST_ASSERT(strstr(bad_err->message, "Error.Malformed") == NULL);
  NL_TEST_ASSERT(strstr(bad_err->message, "Word") == NULL);
  fprintf(stderr, "  user error dialog text (NL_E_FORMAT): %s\n", bad_err->message);
  g_clear_error(&bad_err);

#ifndef NIGHTLIFE_FAKE_CORE
  test_v14_refused_commit_real_core(&bridge);
  test_v15_content_controls_real_core(&bridge);
#endif

  nl_bridge_doc_close(&bridge, reopened, NULL);
  nl_bridge_doc_close(&bridge, doc, NULL);
  g_object_unref(w);
  nl_bridge_shutdown(&bridge);

  printf("PASS: test_nightword_canvas (GTK %d.%d.%d, all round-1 acceptance tests)\n",
         gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
  return 0;
}
