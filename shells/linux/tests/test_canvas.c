#include <assert.h>
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nl_bridge.h"
#include "nl_canvas.h"
#include "nl_window.h"

static void on_err(NightWordCanvas *c, const char *msg, gpointer ud) {
  (void)c; (void)ud;
  fprintf(stderr, "BRIDGE ERROR: %s\n", msg);
}

static void assert_str_bytes_eq(GBytes *bytes, const char *expected) {
  assert(bytes != NULL);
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
  assert(nl_bridge_init(&bridge, &err));
  assert(err == NULL);

  /* 1. Verify command registry returns G1 shortcuts */
  NlCommandList cmds = {0};
  assert(nl_bridge_command_list(&bridge, &cmds, &err));
  assert(cmds.n_entries >= 8);
  bool saw_bold = false, saw_save = false;
  for (size_t i = 0; i < cmds.n_entries; i++) {
    if (strcmp(cmds.entries[i].command_id, "format.bold") == 0) saw_bold = true;
    if (strcmp(cmds.entries[i].command_id, "file.save") == 0) saw_save = true;
  }
  assert(saw_bold && saw_save);
  nl_command_list_free(&cmds);

  /* 2. Create a new document and mount it in NightWordCanvas */
  uint64_t doc = 0;
  assert(nl_bridge_doc_new(&bridge, &doc, &err));
  GtkWidget *w = night_word_canvas_new(&bridge);
  g_object_ref_sink(w);
  g_signal_connect(w, "bridge-error", G_CALLBACK(on_err), NULL);
  NightWordCanvas *canvas = NIGHT_WORD_CANVAS(w);
  night_word_canvas_set_document(canvas, doc);

  /* Verify accessible role and GtkAccessibleText */
  assert(gtk_accessible_get_accessible_role(GTK_ACCESSIBLE(canvas)) == GTK_ACCESSIBLE_ROLE_TEXT_BOX);

  /* 3. Drive canvas insert path headlessly */
  assert(night_word_canvas_insert_text_at_caret(canvas, "Hello NightWord\nSecond line", &err));
  assert(err == NULL);

  uint64_t cp = 99, cb = 99;
  night_word_canvas_get_caret(canvas, &cp, &cb);
  assert(cp == 1);
  assert(cb == strlen("Second line"));

  GtkAccessibleText *at = GTK_ACCESSIBLE_TEXT(canvas);
  GtkAccessibleTextInterface *at_iface = GTK_ACCESSIBLE_TEXT_GET_IFACE(at);
  GBytes *full = at_iface->get_contents(at, 0, G_MAXUINT);
  assert_str_bytes_eq(full, "Hello NightWord\nSecond line");
  assert(at_iface->get_caret_position(at) == (unsigned int)strlen("Hello NightWord\nSecond line"));

  /* 4. Select "NightWord" on paragraph 0 and apply Bold */
  night_word_canvas_select_range(canvas, 0, 6, 0, 15);
  gsize n_sel = 0;
  GtkAccessibleTextRange *ranges = NULL;
  assert(at_iface->get_selection(at, &n_sel, &ranges));
  assert(n_sel == 1 && ranges[0].start == 6 && ranges[0].length == 9);
  g_free(ranges);

  assert(night_word_canvas_toggle_format(canvas, NL_FMT_BOLD, &err));
  const NlDisplayList *dl = night_word_canvas_get_display_list(canvas);
  assert(dl != NULL && dl->n_lines >= 2);
  bool found_bold_run = false;
  for (size_t ri = 0; ri < dl->lines[0].n_runs; ri++) {
    if (dl->lines[0].runs[ri].bold &&
        strstr(dl->lines[0].runs[ri].text, "NightWord") != NULL) {
      found_bold_run = true;
    }
  }
  assert(found_bold_run);

  /* 5. Test Undo & Redo */
  assert(night_word_canvas_undo(canvas, &err));
  assert(night_word_canvas_redo(canvas, &err));

  /* 6. Atomic DOCX round-trip save & reopen */
  GBytes *docx_bytes = NULL;
  assert(nl_bridge_doc_save_docx(&bridge, doc, &docx_bytes, &err));
  gsize dlen = 0;
  const uint8_t *draw = g_bytes_get_data(docx_bytes, &dlen);
  assert(dlen > 50);

  uint64_t reopened = 0;
  assert(nl_bridge_doc_open_docx(&bridge, draw, dlen, &reopened, &err));
  g_bytes_unref(docx_bytes);

  uint64_t pcount = 0;
  assert(nl_bridge_doc_paragraph_count(&bridge, reopened, &pcount, &err));
  assert(pcount == 2);

  char *p0 = NULL, *p1 = NULL;
  assert(nl_bridge_doc_paragraph_text(&bridge, reopened, 0, &p0, &err));
  assert(nl_bridge_doc_paragraph_text(&bridge, reopened, 1, &p1, &err));
  assert(strcmp(p0, "Hello NightWord") == 0);
  assert(strcmp(p1, "Second line") == 0);
  g_free(p0);
  g_free(p1);

  assert(nl_bridge_doc_close(&bridge, reopened, &err));
  assert(nl_bridge_doc_close(&bridge, doc, &err));
  g_object_unref(w);
  nl_bridge_shutdown(&bridge);

  printf("PASS: test_nightword_canvas (GTK %d.%d.%d)\n",
         gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
  return 0;
}
