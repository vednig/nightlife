#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nl_bridge.h"
#include "nl_canvas.h"
#include "nl_window.h"

#define NL_TEST_ASSERT(cond)                                                     \
  do {                                                                           \
    if (!(cond)) {                                                               \
      fprintf(stderr, "TEST ASSERTION FAILED (%s:%d): %s\n", __FILE__, __LINE__, \
              #cond);                                                            \
      abort();                                                                   \
    }                                                                            \
  } while (0)

static void on_err(NightWordCanvas *c, const char *msg, gpointer ud) {
  (void)c;
  (void)ud;
  fprintf(stderr, "BRIDGE ERROR: %s\n", msg);
}

static void assert_str_bytes_eq(GBytes *bytes, const char *expected) {
  NL_TEST_ASSERT(bytes != NULL);
  gsize len = 0;
  const char *data = g_bytes_get_data(bytes, &len);
  if (len != strlen(expected) || memcmp(data, expected, len) != 0) {
    fprintf(stderr, "MISMATCH: got len=%zu '%.*s', expected len=%zu '%s'\n",
            len, (int)len, data ? data : "", strlen(expected), expected);
    abort();
  }
  g_bytes_unref(bytes);
}

int main(int argc, char **argv) {
  (void)argc;
  nl_register_carlito_font(argv[0]);
  gtk_init();

  NlBridge bridge = {0};
  GError *err = NULL;
  NL_TEST_ASSERT(nl_bridge_init(&bridge, &err));
  NL_TEST_ASSERT(err == NULL);

  /* 1. Verify command registry returns G1 shortcuts */
  NlCommandList cmds = {0};
  NL_TEST_ASSERT(nl_bridge_command_list(&bridge, &cmds, &err));
  NL_TEST_ASSERT(cmds.n_entries >= 8);
  bool saw_bold = false, saw_save = false;
  for (size_t i = 0; i < cmds.n_entries; i++) {
    if (strcmp(cmds.entries[i].command_id, "format.bold") == 0) saw_bold = true;
    if (strcmp(cmds.entries[i].command_id, "file.save") == 0) saw_save = true;
  }
  NL_TEST_ASSERT(saw_bold && saw_save);
  nl_command_list_free(&cmds);

  /* 2. Create a new document and mount it in NightWordCanvas */
  uint64_t doc = 0;
  NL_TEST_ASSERT(nl_bridge_doc_new(&bridge, &doc, &err));
  GtkWidget *w = night_word_canvas_new(&bridge);
  g_object_ref_sink(w);
  g_signal_connect(w, "bridge-error", G_CALLBACK(on_err), NULL);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(w);
  night_word_canvas_set_document(canvas, doc);

  /* Verify accessible role and GtkAccessibleText */
  NL_TEST_ASSERT(gtk_accessible_get_accessible_role(GTK_ACCESSIBLE(canvas)) ==
                 GTK_ACCESSIBLE_ROLE_TEXT_BOX);

  /* 3. Drive canvas insert path headlessly */
  NL_TEST_ASSERT(
      night_word_canvas_insert_text_at_caret(canvas, "Hello NightWord\nSecond line", &err));
  NL_TEST_ASSERT(err == NULL);

  uint64_t cp = 99, cb = 99;
  night_word_canvas_get_caret(canvas, &cp, &cb);
  NL_TEST_ASSERT(cp == 1);
  NL_TEST_ASSERT(cb == strlen("Second line"));

  GtkAccessibleText *at = GTK_ACCESSIBLE_TEXT(canvas);
  GtkAccessibleTextInterface *at_iface = GTK_ACCESSIBLE_TEXT_GET_IFACE(at);
  GBytes *full = at_iface->get_contents(at, 0, G_MAXUINT);
  assert_str_bytes_eq(full, "Hello NightWord\nSecond line");
  NL_TEST_ASSERT(at_iface->get_caret_position(at) ==
                 (unsigned int)strlen("Hello NightWord\nSecond line"));

  /* 4. Select "NightWord" on paragraph 0 and apply Bold */
  night_word_canvas_select_range(canvas, 0, 6, 0, 15);
  gsize n_sel = 0;
  GtkAccessibleTextRange *ranges = NULL;
  NL_TEST_ASSERT(at_iface->get_selection(at, &n_sel, &ranges));
  NL_TEST_ASSERT(n_sel == 1 && ranges[0].start == 6 && ranges[0].length == 9);
  g_free(ranges);

  NL_TEST_ASSERT(night_word_canvas_toggle_format(canvas, NL_FORMAT_BOLD, &err));
  const NlDisplayList *dl = night_word_canvas_get_display_list(canvas);
  NL_TEST_ASSERT(dl != NULL && dl->n_lines >= 2);
  bool found_bold_run = false;
  for (size_t ri = 0; ri < dl->lines[0].n_runs; ri++) {
    if (dl->lines[0].runs[ri].bold &&
        strstr(dl->lines[0].runs[ri].text, "NightWord") != NULL) {
      found_bold_run = true;
    }
  }
  NL_TEST_ASSERT(found_bold_run);

  /* 5. Test U+000B soft line break inside paragraph */
  night_word_canvas_select_range(canvas, 1, strlen("Second line"), 1, strlen("Second line"));
  NL_TEST_ASSERT(night_word_canvas_insert_text_at_caret(canvas, "\x0bSoftBreak", &err));
  NL_TEST_ASSERT(err == NULL);
  uint64_t pcount_after_sb = 0;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(&bridge, doc, &pcount_after_sb, &err));
  NL_TEST_ASSERT(pcount_after_sb == 2); /* U+000B stays in paragraph 1 */
  NL_TEST_ASSERT(night_word_canvas_undo(canvas, &err)); /* Undo soft break */

  /* 6. Test Undo & Redo on Bold formatting */
  NL_TEST_ASSERT(night_word_canvas_undo(canvas, &err));
  NL_TEST_ASSERT(night_word_canvas_redo(canvas, &err));

  /* 7. Atomic DOCX round-trip save & reopen */
  GBytes *docx_bytes = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_save_docx(&bridge, doc, &docx_bytes, &err));
  gsize dlen = 0;
  const uint8_t *draw = g_bytes_get_data(docx_bytes, &dlen);
  NL_TEST_ASSERT(dlen > 50);

  uint64_t reopened = 0;
  NL_TEST_ASSERT(nl_bridge_doc_open_docx(&bridge, draw, dlen, &reopened, &err));
  g_bytes_unref(docx_bytes);

  uint64_t pcount = 0;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_count(&bridge, reopened, &pcount, &err));
  NL_TEST_ASSERT(pcount == 2);

  char *p0 = NULL, *p1 = NULL;
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(&bridge, reopened, 0, &p0, &err));
  NL_TEST_ASSERT(nl_bridge_doc_paragraph_text(&bridge, reopened, 1, &p1, &err));
  NL_TEST_ASSERT(strcmp(p0, "Hello NightWord") == 0);
  NL_TEST_ASSERT(strcmp(p1, "Second line") == 0);
  g_free(p0);
  g_free(p1);

  NL_TEST_ASSERT(nl_bridge_doc_close(&bridge, reopened, &err));
  NL_TEST_ASSERT(nl_bridge_doc_close(&bridge, doc, &err));
  g_object_unref(w);
  nl_bridge_shutdown(&bridge);

  printf("PASS: test_nightword_canvas (GTK %d.%d.%d, real core)\n",
         gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
  return 0;
}
