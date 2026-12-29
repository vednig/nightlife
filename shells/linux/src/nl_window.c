#include "nl_window.h"
#include "nl_canvas.h"
#include "nl_file_io.h"

#include <string.h>

typedef enum {
  PENDING_NONE = 0,
  PENDING_CLOSE,
  PENDING_NEW,
  PENDING_OPEN_PICKER,
  PENDING_OPEN_PATH
} PendingAction;

struct _NightWordWindow {
  AdwApplicationWindow parent_instance;

  NlBridge *bridge;
  uint64_t doc;
  GFile *current_file;
  NlFidelityReport fidelity;
  bool has_fidelity;
  bool content_loss_confirmed;
  bool updating_toggles;
  bool force_close;
  bool doc_dirty;
  bool write_failed_dirty;

  PendingAction pending_action;
  char *pending_open_path;
  bool prompt_open;

  AdwWindowTitle *window_title;
  AdwViewStack *view_stack;
  AdwBanner *fidelity_banner;
  NightWordCanvas *canvas;
  GtkScrolledWindow *scroll;

  GtkToggleButton *bold_btn;
  GtkToggleButton *italic_btn;
  GtkToggleButton *underline_btn;
  GtkButton *undo_btn;
  GtkButton *redo_btn;
  GtkLabel *zoom_label;
  GtkLabel *status_left;
  GtkLabel *status_right;

  GtkLabel *backstage_info_label;
};

G_DEFINE_FINAL_TYPE(NightWordWindow, night_word_window, ADW_TYPE_APPLICATION_WINDOW)

void night_word_window_show_error(NightWordWindow *self, const char *title, const char *detail) {
  AdwAlertDialog *dlg = ADW_ALERT_DIALOG(adw_alert_dialog_new(
      title ? title : "Error", detail ? detail : "Unknown error"));
  adw_alert_dialog_add_response(dlg, "ok", "OK");
  adw_alert_dialog_set_default_response(dlg, "ok");
  adw_dialog_present(ADW_DIALOG(dlg), GTK_WIDGET(self));
}

static void show_error_from_gerror(NightWordWindow *self, const char *title, GError *err) {
  if (!err) return;
  night_word_window_show_error(self, title, err->message);
}

bool night_word_window_is_dirty(NightWordWindow *self) {
  bool core_dirty = false;
  if (self->bridge && self->bridge->initialized && !self->bridge->trapped && self->doc != 0) {
    GError *err = NULL;
    if (nl_bridge_doc_is_dirty(self->bridge, self->doc, &core_dirty, &err)) {
      return core_dirty || self->write_failed_dirty;
    }
    g_clear_error(&err);
    /* PL-019: On dirty-check failure / trapped context, fall back to shell-tracked dirty state */
    return self->doc_dirty || self->write_failed_dirty;
  }
  return self->doc_dirty || self->write_failed_dirty;
}

static void update_title_and_status(NightWordWindow *self) {
  bool dirty = night_word_window_is_dirty(self);

  char *base = self->current_file ? g_file_get_basename(self->current_file) : g_strdup("Untitled.docx");
  char *title_str = g_strdup_printf("%s%s", dirty ? "• " : "", base);
  adw_window_title_set_title(self->window_title, title_str);
  adw_window_title_set_subtitle(self->window_title, "NightWord");

  char *win_title = g_strdup_printf("%s — NightWord", title_str);
  gtk_window_set_title(GTK_WINDOW(self), win_title);
  g_free(win_title);
  g_free(title_str);
  g_free(base);

  uint64_t pcount = 0;
  if (self->bridge && self->bridge->initialized && !self->bridge->trapped && self->doc != 0) {
    GError *err = NULL;
    if (!nl_bridge_doc_paragraph_count(self->bridge, self->doc, &pcount, &err)) {
      g_clear_error(&err);
    }
  }
  uint64_t ln = 1, col = 1;
  night_word_canvas_get_caret_line_col(self->canvas, &ln, &col);

  /* PL-020: Show human Line/Col rather than internal paragraph/byte offsets */
  char *left = g_strdup_printf("Ln %llu, Col %llu  ·  Paragraphs: %llu",
                               (unsigned long long)ln,
                               (unsigned long long)col,
                               (unsigned long long)pcount);
  gtk_label_set_text(self->status_left, left);
  g_free(left);

  const char *fmt = (self->has_fidelity && self->fidelity.format) ? self->fidelity.format : "docx";
  const char *lvl = (self->has_fidelity && self->fidelity.level) ? self->fidelity.level : "F1";
#ifdef NIGHTLIFE_FAKE_CORE
  char *right = g_strdup_printf("Format: %s (%s)  ·  Test Double Core", fmt, lvl);
#else
  char *right = g_strdup_printf("Format: %s (%s)", fmt, lvl);
#endif
  gtk_label_set_text(self->status_right, right);
  g_free(right);

  char *ztxt = g_strdup_printf("%d%%", (int)(night_word_canvas_get_zoom(self->canvas) * 100.0 + 0.5));
  gtk_label_set_text(self->zoom_label, ztxt);
  g_free(ztxt);
}

static void refresh_fidelity(NightWordWindow *self) {
  nl_fidelity_report_free(&self->fidelity);
  self->has_fidelity = false;
  if (!self->bridge || !self->bridge->initialized || self->bridge->trapped || self->doc == 0) {
    adw_banner_set_revealed(self->fidelity_banner, FALSE);
    return;
  }

  GError *err = NULL;
  if (!nl_bridge_doc_fidelity_report(self->bridge, self->doc, &self->fidelity, &err)) {
    show_error_from_gerror(self, "Fidelity Report Error", err);
    g_clear_error(&err);
    adw_banner_set_revealed(self->fidelity_banner, FALSE);
    return;
  }
  self->has_fidelity = true;

  if (self->fidelity.n_unsupported > 0) {
    bool has_placeholder = false;
    bool has_not_rendered = false;
    for (size_t i = 0; i < self->fidelity.n_unsupported; i++) {
      const char *h = self->fidelity.unsupported[i].handling;
      if (h && strcmp(h, "placeholder-rendered") == 0) has_placeholder = true;
      if (h && strcmp(h, "not-rendered") == 0) has_not_rendered = true;
    }

    /* PL-008: Banner clearly indicates non-editable/not-shown items vs placeholder */
    const char *visibility_msg =
        has_placeholder
            ? "visible as a placeholder and preserved on save"
            : (has_not_rendered
                   ? "not shown for editing, preserved on save"
                   : "preserved verbatim on save");

    char *msg = g_strdup_printf(
        "%zu unsupported construct type(s) (%s): %s.%s",
        self->fidelity.n_unsupported,
        self->fidelity.level ? self->fidelity.level : "F1",
        visibility_msg,
        self->fidelity.content_loss ? " Saving may lose unsupported content." : "");
    adw_banner_set_title(self->fidelity_banner, msg);
    adw_banner_set_revealed(self->fidelity_banner, TRUE);
    g_free(msg);
  } else {
    adw_banner_set_revealed(self->fidelity_banner, FALSE);
  }

  if (self->backstage_info_label) {
    char *summary = g_strdup_printf(
        "Format: %s · Level: %s · Preserved parts: %zu · Unsupported constructs: %zu · Content loss: %s",
        self->fidelity.format ? self->fidelity.format : "docx",
        self->fidelity.level ? self->fidelity.level : "F1",
        self->fidelity.n_preserved_parts,
        self->fidelity.n_unsupported,
        self->fidelity.content_loss ? "Yes" : "No");
    gtk_label_set_text(self->backstage_info_label, summary);
    g_free(summary);
  }
}

static void sync_format_toggles(NightWordWindow *self) {
  bool b = false, i = false, u = false;
  night_word_canvas_get_active_format(self->canvas, &b, &i, &u);
  self->updating_toggles = true;
  gtk_toggle_button_set_active(self->bold_btn, b);
  gtk_toggle_button_set_active(self->italic_btn, i);
  gtk_toggle_button_set_active(self->underline_btn, u);
  self->updating_toggles = false;
  update_title_and_status(self);
}

static void show_fidelity_dialog(NightWordWindow *self) {
  refresh_fidelity(self);
  AdwDialog *dlg = adw_dialog_new();
  adw_dialog_set_title(dlg, "Document Info and Fidelity Report");
  adw_dialog_set_content_width(dlg, 460);
  adw_dialog_set_content_height(dlg, 420);

  AdwToolbarView *tv = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
  AdwHeaderBar *hb = ADW_HEADER_BAR(adw_header_bar_new());
  adw_toolbar_view_add_top_bar(tv, GTK_WIDGET(hb));

  GtkScrolledWindow *scroll = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  gtk_scrolled_window_set_policy(scroll, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

  GtkBox *box = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 16));
  gtk_widget_set_margin_top(GTK_WIDGET(box), 16);
  gtk_widget_set_margin_bottom(GTK_WIDGET(box), 16);
  gtk_widget_set_margin_start(GTK_WIDGET(box), 16);
  gtk_widget_set_margin_end(GTK_WIDGET(box), 16);

  AdwPreferencesGroup *meta_grp = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(meta_grp, "Package Summary");

  AdwActionRow *fmt_row = ADW_ACTION_ROW(adw_action_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(fmt_row), "Format &amp; Fidelity Level");
  char *fmt_sub = g_strdup_printf("%s · %s",
                                  (self->has_fidelity && self->fidelity.format) ? self->fidelity.format : "docx",
                                  (self->has_fidelity && self->fidelity.level) ? self->fidelity.level : "F1");
  adw_action_row_set_subtitle(fmt_row, fmt_sub);
  g_free(fmt_sub);
  adw_preferences_group_add(meta_grp, GTK_WIDGET(fmt_row));

  AdwActionRow *loss_row = ADW_ACTION_ROW(adw_action_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(loss_row), "Potential Content Loss on Save");
  adw_action_row_set_subtitle(loss_row, (self->has_fidelity && self->fidelity.content_loss)
                                            ? "Yes — unsupported constructs may not survive edits"
                                            : "No");
  adw_preferences_group_add(meta_grp, GTK_WIDGET(loss_row));
  gtk_box_append(box, GTK_WIDGET(meta_grp));

  AdwPreferencesGroup *unsup_grp = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(unsup_grp, "Unsupported Constructs");
  if (!self->has_fidelity || self->fidelity.n_unsupported == 0) {
    AdwActionRow *none = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(none), "None");
    adw_action_row_set_subtitle(none, "All constructs in this document are supported in G1.");
    adw_preferences_group_add(unsup_grp, GTK_WIDGET(none));
  } else {
    for (size_t i = 0; i < self->fidelity.n_unsupported; i++) {
      const NlUnsupportedConstruct *u = &self->fidelity.unsupported[i];
      AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
      adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), u->construct);
      const char *note = (u->handling && strcmp(u->handling, "not-rendered") == 0)
                             ? "not shown for editing, kept on save"
                             : (u->handling && strcmp(u->handling, "placeholder-rendered") == 0)
                                   ? "visible as a placeholder, preserved on save"
                                   : (u->handling ? u->handling : "preserved-verbatim");
      char *sub = g_strdup_printf("Count: %llu · %s · Location: %s",
                                  (unsigned long long)u->count, note, u->location);
      adw_action_row_set_subtitle(row, sub);
      g_free(sub);
      adw_preferences_group_add(unsup_grp, GTK_WIDGET(row));
    }
  }
  gtk_box_append(box, GTK_WIDGET(unsup_grp));

  AdwPreferencesGroup *parts_grp = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(parts_grp, "Preserved Package Parts");
  if (!self->has_fidelity || self->fidelity.n_preserved_parts == 0) {
    AdwActionRow *none = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(none), "None");
    adw_preferences_group_add(parts_grp, GTK_WIDGET(none));
  } else {
    for (size_t i = 0; i < self->fidelity.n_preserved_parts; i++) {
      AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
      adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), self->fidelity.preserved_parts[i]);
      adw_preferences_group_add(parts_grp, GTK_WIDGET(row));
    }
  }
  gtk_box_append(box, GTK_WIDGET(parts_grp));

  gtk_scrolled_window_set_child(scroll, GTK_WIDGET(box));
  adw_toolbar_view_set_content(tv, GTK_WIDGET(scroll));
  adw_dialog_set_child(dlg, GTK_WIDGET(tv));
  adw_dialog_present(dlg, GTK_WIDGET(self));
}

/* ---------------- Atomic Save & Pending Action Flow (PL-001, PL-005, PL-015, PL-019) ---------------- */

static void perform_open_picker(NightWordWindow *self);

static void clear_pending_action(NightWordWindow *self) {
  self->pending_action = PENDING_NONE;
  g_clear_pointer(&self->pending_open_path, g_free);
}

static void complete_pending_action(NightWordWindow *self) {
  PendingAction act = self->pending_action;
  char *path = g_strdup(self->pending_open_path);
  clear_pending_action(self);

  switch (act) {
    case PENDING_CLOSE:
      self->force_close = true;
      gtk_window_close(GTK_WINDOW(self));
      break;
    case PENDING_NEW:
      night_word_window_new_document(self);
      break;
    case PENDING_OPEN_PICKER:
      perform_open_picker(self);
      break;
    case PENDING_OPEN_PATH:
      if (path) {
        GError *err = NULL;
        if (!night_word_window_open_path(self, path, &err)) {
          show_error_from_gerror(self, "Open Failed", err);
          g_clear_error(&err);
        }
      }
      break;
    case PENDING_NONE:
    default:
      break;
  }
  g_free(path);
}

static bool write_doc_atomic(NightWordWindow *self, GFile *file, GError **error) {
  bool was_dirty = night_word_window_is_dirty(self);
  char *path = g_file_get_path(file);
  if (!path) {
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "Destination file has no local path");
    return false;
  }

  GBytes *bytes = NULL;
  if (!nl_bridge_doc_save_docx(self->bridge, self->doc, &bytes, error)) {
    g_free(path);
    return false;
  }
  gsize len = 0;
  const uint8_t *raw = g_bytes_get_data(bytes, &len);
  /* PL-005: POSIX atomic save resolving symlinks & preserving permissions */
  bool ok = nl_atomic_write_file(path, raw, len, error);
  g_bytes_unref(bytes);
  g_free(path);

  if (!ok) {
    self->write_failed_dirty = was_dirty || true;
    update_title_and_status(self);
    return false;
  }

  GError *mark_err = NULL;
  if (!nl_bridge_doc_mark_saved(self->bridge, self->doc, &mark_err)) {
    g_clear_error(&mark_err);
  }
  self->doc_dirty = false;
  self->write_failed_dirty = false;
  return true;
}

static void perform_save_as(NightWordWindow *self);

static void on_save_file_chosen(GObject *src, GAsyncResult *res, gpointer user_data) {
  NightWordWindow *self = NIGHT_WORD_WINDOW(user_data);
  GError *err = NULL;
  GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(src), res, &err);
  if (!file) {
    if (err && !g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
      show_error_from_gerror(self, "Save As Failed", err);
    }
    g_clear_error(&err);
    clear_pending_action(self);
    return;
  }
  if (!write_doc_atomic(self, file, &err)) {
    show_error_from_gerror(self, "Save Failed", err);
    g_clear_error(&err);
    g_object_unref(file);
    clear_pending_action(self);
    return;
  }
  g_set_object(&self->current_file, file);
  g_object_unref(file);
  update_title_and_status(self);
  complete_pending_action(self);
}

static void perform_save_as(NightWordWindow *self) {
  GtkFileDialog *dlg = gtk_file_dialog_new();
  gtk_file_dialog_set_title(dlg, "Save Document As");
  /* PL-015: Seed current file/folder when available, else Untitled.docx */
  if (self->current_file) {
    gtk_file_dialog_set_initial_file(dlg, self->current_file);
  } else {
    gtk_file_dialog_set_initial_name(dlg, "Untitled.docx");
  }
  GtkFileFilter *filter = gtk_file_filter_new();
  gtk_file_filter_set_name(filter, "DOCX Documents (*.docx)");
  gtk_file_filter_add_suffix(filter, "docx");
  GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
  g_list_store_append(filters, filter);
  gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));
  g_object_unref(filter);
  g_object_unref(filters);

  gtk_file_dialog_save(dlg, GTK_WINDOW(self), NULL, on_save_file_chosen, self);
  g_object_unref(dlg);
}

static void do_save_now(NightWordWindow *self) {
  if (!self->current_file) {
    perform_save_as(self);
    return;
  }
  GError *err = NULL;
  if (!write_doc_atomic(self, self->current_file, &err)) {
    show_error_from_gerror(self, "Save Failed", err);
    g_clear_error(&err);
    clear_pending_action(self);
    return;
  }
  update_title_and_status(self);
  complete_pending_action(self);
}

static void on_content_loss_response(AdwAlertDialog *dlg, const char *response, gpointer user_data) {
  (void)dlg;
  NightWordWindow *self = NIGHT_WORD_WINDOW(user_data);
  if (g_strcmp0(response, "save") == 0) {
    self->content_loss_confirmed = true;
    do_save_now(self);
  } else {
    clear_pending_action(self);
  }
}

static void trigger_save(NightWordWindow *self, bool save_as) {
  /* PL-019: Re-read fidelity report right before saving so content_loss is current */
  refresh_fidelity(self);
  if (self->has_fidelity && self->fidelity.content_loss && !self->content_loss_confirmed) {
    AdwAlertDialog *dlg = ADW_ALERT_DIALOG(adw_alert_dialog_new(
        "Potential Content Loss",
        "This document contains constructs that are not supported for editing in G1. Saving may lose unsupported content."));
    adw_alert_dialog_add_responses(dlg, "cancel", "Cancel", "save", "Save Anyway", NULL);
    adw_alert_dialog_set_response_appearance(dlg, "save", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_default_response(dlg, "cancel");
    adw_alert_dialog_set_close_response(dlg, "cancel");
    g_signal_connect(dlg, "response", G_CALLBACK(on_content_loss_response), self);
    adw_dialog_present(ADW_DIALOG(dlg), GTK_WIDGET(self));
    return;
  }
  if (save_as) perform_save_as(self);
  else do_save_now(self);
}

static void on_dirty_guard_response(AdwAlertDialog *dlg, const char *response, gpointer user_data) {
  (void)dlg;
  NightWordWindow *self = NIGHT_WORD_WINDOW(user_data);
  self->prompt_open = false;
  if (g_strcmp0(response, "discard") == 0) {
    self->doc_dirty = false;
    self->write_failed_dirty = false;
    complete_pending_action(self);
  } else if (g_strcmp0(response, "save") == 0) {
    trigger_save(self, false);
  } else {
    clear_pending_action(self);
  }
}

static void run_with_dirty_guard(NightWordWindow *self, PendingAction action, const char *path) {
  clear_pending_action(self);
  self->pending_action = action;
  if (path) self->pending_open_path = g_strdup(path);

  if (!night_word_window_is_dirty(self)) {
    complete_pending_action(self);
    return;
  }

  self->prompt_open = true;
  AdwAlertDialog *dlg = ADW_ALERT_DIALOG(adw_alert_dialog_new(
      "Save Changes?",
      "Your document has unsaved edits that will be lost if you continue without saving."));
  adw_alert_dialog_add_responses(dlg,
                                 "discard", "Discard",
                                 "cancel", "Cancel",
                                 "save", "Save",
                                 NULL);
  adw_alert_dialog_set_response_appearance(dlg, "discard", ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_response_appearance(dlg, "save", ADW_RESPONSE_SUGGESTED);
  adw_alert_dialog_set_default_response(dlg, "save");
  adw_alert_dialog_set_close_response(dlg, "cancel");
  g_signal_connect(dlg, "response", G_CALLBACK(on_dirty_guard_response), self);
  adw_dialog_present(ADW_DIALOG(dlg), GTK_WIDGET(self));
}

bool night_word_window_open_path(NightWordWindow *self, const char *path, GError **error) {
  GFile *file = g_file_new_for_path(path);
  char *contents = NULL;
  gsize len = 0;
  if (!g_file_load_contents(file, NULL, &contents, &len, NULL, error)) {
    g_object_unref(file);
    return false;
  }

  uint64_t new_doc = 0;
  if (!nl_bridge_doc_open_docx(self->bridge, (const uint8_t *)contents, len, &new_doc, error)) {
    g_free(contents);
    g_object_unref(file);
    return false;
  }
  g_free(contents);

  if (self->doc != 0) {
    nl_bridge_doc_close(self->bridge, self->doc, NULL);
  }
  self->doc = new_doc;
  self->content_loss_confirmed = false;
  self->doc_dirty = false;
  self->write_failed_dirty = false;
  g_set_object(&self->current_file, file);
  g_object_unref(file);

  night_word_canvas_set_document(self->canvas, self->doc);
  refresh_fidelity(self);
  sync_format_toggles(self);
  adw_view_stack_set_visible_child_name(self->view_stack, "home");
  return true;
}

void night_word_window_request_open_path(NightWordWindow *self, const char *path) {
  run_with_dirty_guard(self, PENDING_OPEN_PATH, path);
}

void night_word_window_request_new(NightWordWindow *self) {
  run_with_dirty_guard(self, PENDING_NEW, NULL);
}

bool night_word_window_save_to_path(NightWordWindow *self, const char *path, GError **error) {
  GFile *file = g_file_new_for_path(path);
  bool ok = write_doc_atomic(self, file, error);
  if (ok) {
    g_set_object(&self->current_file, file);
    update_title_and_status(self);
  }
  g_object_unref(file);
  return ok;
}

void night_word_window_new_document(NightWordWindow *self) {
  GError *err = NULL;
  uint64_t new_doc = 0;
  if (!nl_bridge_doc_new(self->bridge, &new_doc, &err)) {
    show_error_from_gerror(self, "New Document Failed", err);
    g_clear_error(&err);
    return;
  }
  if (self->doc != 0) {
    nl_bridge_doc_close(self->bridge, self->doc, NULL);
  }
  self->doc = new_doc;
  self->content_loss_confirmed = false;
  self->doc_dirty = false;
  self->write_failed_dirty = false;
  g_clear_object(&self->current_file);
  night_word_canvas_set_document(self->canvas, self->doc);
  refresh_fidelity(self);
  sync_format_toggles(self);
  adw_view_stack_set_visible_child_name(self->view_stack, "home");
}

static void on_open_file_chosen(GObject *src, GAsyncResult *res, gpointer user_data) {
  NightWordWindow *self = NIGHT_WORD_WINDOW(user_data);
  GError *err = NULL;
  GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, &err);
  if (!file) {
    if (err && !g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
      show_error_from_gerror(self, "Open Failed", err);
    }
    g_clear_error(&err);
    return;
  }
  char *path = g_file_get_path(file);
  if (path) {
    if (!night_word_window_open_path(self, path, &err)) {
      show_error_from_gerror(self, "Open Failed", err);
      g_clear_error(&err);
    }
    g_free(path);
  }
  g_object_unref(file);
}

static void perform_open_picker(NightWordWindow *self) {
  GtkFileDialog *dlg = gtk_file_dialog_new();
  gtk_file_dialog_set_title(dlg, "Open DOCX Document");
  GtkFileFilter *filter = gtk_file_filter_new();
  gtk_file_filter_set_name(filter, "DOCX Documents (*.docx)");
  gtk_file_filter_add_suffix(filter, "docx");
  GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
  g_list_store_append(filters, filter);
  gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));
  g_object_unref(filter);
  g_object_unref(filters);

  gtk_file_dialog_open(dlg, GTK_WINDOW(self), NULL, on_open_file_chosen, self);
  g_object_unref(dlg);
}

/* ---------------- Actions & Signals ---------------- */

static void act_new(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  night_word_window_request_new(NIGHT_WORD_WINDOW(ud));
}

static void act_open(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  run_with_dirty_guard(NIGHT_WORD_WINDOW(ud), PENDING_OPEN_PICKER, NULL);
}

static void act_save(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  clear_pending_action(self);
  trigger_save(self, false);
}

static void act_save_as(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  clear_pending_action(self);
  trigger_save(self, true);
}

static void act_close_doc(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  gtk_window_close(GTK_WINDOW(ud));
}

static void act_info(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  show_fidelity_dialog(NIGHT_WORD_WINDOW(ud));
}

static void act_undo(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  GError *err = NULL;
  if (!night_word_canvas_undo(self->canvas, &err)) {
    show_error_from_gerror(self, "Undo Failed", err);
    g_clear_error(&err);
  }
}

static void act_redo(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  GError *err = NULL;
  if (!night_word_canvas_redo(self->canvas, &err)) {
    show_error_from_gerror(self, "Redo Failed", err);
    g_clear_error(&err);
  }
}

static void act_cut(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  GdkClipboard *cb = gtk_widget_get_clipboard(GTK_WIDGET(self->canvas));
  GError *err = NULL;
  if (!night_word_canvas_cut(self->canvas, cb, &err)) {
    show_error_from_gerror(self, "Cut Failed", err);
    g_clear_error(&err);
  }
}

static void act_copy(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  GdkClipboard *cb = gtk_widget_get_clipboard(GTK_WIDGET(self->canvas));
  night_word_canvas_copy(self->canvas, cb);
}

static void act_paste(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  GdkClipboard *cb = gtk_widget_get_clipboard(GTK_WIDGET(self->canvas));
  night_word_canvas_paste(self->canvas, cb);
}

static void act_select_all(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  night_word_canvas_select_all(NIGHT_WORD_WINDOW(ud)->canvas);
}

static void handle_format_bit(NightWordWindow *self, uint32_t bit) {
  GError *err = NULL;
  if (!night_word_canvas_toggle_format(self->canvas, bit, &err)) {
    show_error_from_gerror(self, "Formatting Failed", err);
    g_clear_error(&err);
  }
  gtk_widget_grab_focus(GTK_WIDGET(self->canvas));
}

static void act_bold(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  handle_format_bit(NIGHT_WORD_WINDOW(ud), NL_FORMAT_BOLD);
}

static void act_italic(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  handle_format_bit(NIGHT_WORD_WINDOW(ud), NL_FORMAT_ITALIC);
}

static void act_underline(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  handle_format_bit(NIGHT_WORD_WINDOW(ud), NL_FORMAT_UNDERLINE);
}

static void act_zoom_in(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  night_word_canvas_set_zoom(self->canvas, night_word_canvas_get_zoom(self->canvas) + 0.15);
  update_title_and_status(self);
}

static void act_zoom_out(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  night_word_canvas_set_zoom(self->canvas, night_word_canvas_get_zoom(self->canvas) - 0.15);
  update_title_and_status(self);
}

static void act_return_home(GSimpleAction *a, GVariant *p, gpointer ud) {
  (void)a; (void)p;
  NightWordWindow *self = NIGHT_WORD_WINDOW(ud);
  adw_view_stack_set_visible_child_name(self->view_stack, "home");
  gtk_widget_grab_focus(GTK_WIDGET(self->canvas));
}

static void on_fmt_btn_toggled(GtkToggleButton *btn, gpointer user_data) {
  NightWordWindow *self = NIGHT_WORD_WINDOW(user_data);
  if (self->updating_toggles) return;
  if (btn == self->bold_btn) handle_format_bit(self, NL_FORMAT_BOLD);
  else if (btn == self->italic_btn) handle_format_bit(self, NL_FORMAT_ITALIC);
  else if (btn == self->underline_btn) handle_format_bit(self, NL_FORMAT_UNDERLINE);
}

static void on_banner_button_clicked(AdwBanner *banner, gpointer user_data) {
  (void)banner;
  show_fidelity_dialog(NIGHT_WORD_WINDOW(user_data));
}

static void on_canvas_doc_changed(NightWordCanvas *c, gpointer user_data) {
  (void)c;
  NightWordWindow *self = NIGHT_WORD_WINDOW(user_data);
  self->doc_dirty = true;
  update_title_and_status(self);
}

static void on_canvas_caret_moved(NightWordCanvas *c, gpointer user_data) {
  (void)c;
  update_title_and_status(NIGHT_WORD_WINDOW(user_data));
}

static void on_canvas_fmt_changed(NightWordCanvas *c, gpointer user_data) {
  (void)c;
  sync_format_toggles(NIGHT_WORD_WINDOW(user_data));
}

static void on_canvas_bridge_error(NightWordCanvas *c, const char *msg, gpointer user_data) {
  (void)c;
  night_word_window_show_error(NIGHT_WORD_WINDOW(user_data), "Core Bridge Error", msg);
}

static gboolean on_close_request(GtkWindow *win, gpointer user_data) {
  (void)win;
  NightWordWindow *self = NIGHT_WORD_WINDOW(user_data);
  if (self->force_close) return FALSE;
  if (!night_word_window_is_dirty(self)) return FALSE;
  run_with_dirty_guard(self, PENDING_CLOSE, NULL);
  return TRUE;
}

static char *convert_registry_accel_to_gtk(const char *spec) {
  if (!spec || !*spec || strcmp(spec, "-") == 0) return NULL;
  GString *out = g_string_new("");
  char **parts = g_strsplit(spec, "+", -1);
  for (size_t i = 0; parts[i] != NULL; i++) {
    const char *p = parts[i];
    if (g_ascii_strcasecmp(p, "Ctrl") == 0) g_string_append(out, "<Control>");
    else if (g_ascii_strcasecmp(p, "Cmd") == 0) g_string_append(out, "<Primary>");
    else if (g_ascii_strcasecmp(p, "Shift") == 0) g_string_append(out, "<Shift>");
    else if (g_ascii_strcasecmp(p, "Alt") == 0 || g_ascii_strcasecmp(p, "Option") == 0)
      g_string_append(out, "<Alt>");
    else if (strlen(p) == 1 && p[0] >= 'A' && p[0] <= 'Z')
      g_string_append_c(out, (char)(p[0] - 'A' + 'a'));
    else
      g_string_append(out, p);
  }
  g_strfreev(parts);
  return g_string_free(out, FALSE);
}

static void register_shortcuts_from_bridge(NightWordWindow *self) {
  GtkApplication *app = gtk_window_get_application(GTK_WINDOW(self));
  if (!app || !self->bridge || !self->bridge->initialized) return;

  NlCommandList list = {0};
  GError *err = NULL;
  if (!nl_bridge_command_list(self->bridge, &list, &err)) {
    g_clear_error(&err);
    return;
  }

  static const struct {
    const char *cmd_id;
    const char *action;
  } map[] = {
      {"file.new", "win.new"},
      {"file.open", "win.open"},
      {"file.save", "win.save"},
      {"file.save_as", "win.save-as"},
      {"file.close", "win.close-doc"},
      {"file.info", "win.info"},
      {"edit.undo", "win.undo"},
      {"edit.redo", "win.redo"},
      {"edit.cut", "win.cut"},
      {"edit.copy", "win.copy"},
      {"edit.paste", "win.paste"},
      {"edit.select_all", "win.select-all"},
      {"format.bold", "win.toggle-bold"},
      {"format.italic", "win.toggle-italic"},
      {"format.underline", "win.toggle-underline"},
  };

  for (size_t i = 0; i < list.n_entries; i++) {
    const NlCommandEntry *e = &list.entries[i];
#ifdef __APPLE__
    const char *disp = e->shortcut_mac;
#else
    const char *disp = e->shortcut_win;
#endif
    char *gtk_accel = convert_registry_accel_to_gtk(disp);

    for (size_t m = 0; m < G_N_ELEMENTS(map); m++) {
      if (strcmp(e->command_id, map[m].cmd_id) == 0) {
        if (gtk_accel) {
          const char *accels[] = {gtk_accel, NULL};
          gtk_application_set_accels_for_action(app, map[m].action, accels);
        }
        if (disp && strcmp(disp, "-") != 0) {
          char *tip = g_strdup_printf("%s (%s)", e->label, disp);
          if (strcmp(e->command_id, "edit.undo") == 0) gtk_widget_set_tooltip_text(GTK_WIDGET(self->undo_btn), tip);
          else if (strcmp(e->command_id, "edit.redo") == 0) gtk_widget_set_tooltip_text(GTK_WIDGET(self->redo_btn), tip);
          else if (strcmp(e->command_id, "format.bold") == 0) gtk_widget_set_tooltip_text(GTK_WIDGET(self->bold_btn), tip);
          else if (strcmp(e->command_id, "format.italic") == 0) gtk_widget_set_tooltip_text(GTK_WIDGET(self->italic_btn), tip);
          else if (strcmp(e->command_id, "format.underline") == 0) gtk_widget_set_tooltip_text(GTK_WIDGET(self->underline_btn), tip);
          g_free(tip);
        }
        break;
      }
    }
    g_free(gtk_accel);
  }

  nl_command_list_free(&list);
}

static GtkWidget *build_backstage_page(NightWordWindow *self) {
  AdwClamp *clamp = ADW_CLAMP(adw_clamp_new());
  adw_clamp_set_maximum_size(clamp, 640);

  GtkBox *box = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 18));
  gtk_widget_set_margin_top(GTK_WIDGET(box), 24);
  gtk_widget_set_margin_bottom(GTK_WIDGET(box), 24);
  gtk_widget_set_margin_start(GTK_WIDGET(box), 20);
  gtk_widget_set_margin_end(GTK_WIDGET(box), 20);

  AdwPreferencesGroup *file_grp = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(file_grp, "File");
  adw_preferences_group_set_description(file_grp, "Manage NightWord DOCX documents");

  struct {
    const char *title;
    const char *sub;
    const char *icon;
    const char *action;
  } rows[] = {
      {"New Document", "Start a blank NightWord DOCX document", "document-new-symbolic", "win.new"},
      {"Open…", "Open an existing DOCX file", "document-open-symbolic", "win.open"},
      {"Save", "Write changes atomically to disk", "document-save-symbolic", "win.save"},
      {"Save As…", "Save a copy under a new file name", "document-save-as-symbolic", "win.save-as"},
      {"Document Info and Fidelity Report", "Inspect preserved parts and unsupported constructs", "dialog-information-symbolic", "win.info"},
  };

  for (size_t i = 0; i < G_N_ELEMENTS(rows); i++) {
    AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), rows[i].title);
    adw_action_row_set_subtitle(row, rows[i].sub);
    adw_action_row_add_prefix(row, gtk_image_new_from_icon_name(rows[i].icon));
    gtk_actionable_set_action_name(GTK_ACTIONABLE(row), rows[i].action);
    adw_preferences_group_add(file_grp, GTK_WIDGET(row));
  }
  gtk_box_append(box, GTK_WIDGET(file_grp));

  self->backstage_info_label = GTK_LABEL(gtk_label_new("Format: docx · Level: F1"));
  gtk_label_set_wrap(self->backstage_info_label, TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self->backstage_info_label), "nl-group-caption");
  gtk_box_append(box, GTK_WIDGET(self->backstage_info_label));

  GtkButton *back_btn = GTK_BUTTON(gtk_button_new_with_label("Return to Document"));
  gtk_widget_add_css_class(GTK_WIDGET(back_btn), "suggested-action");
  gtk_widget_set_halign(GTK_WIDGET(back_btn), GTK_ALIGN_START);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(back_btn), "win.return-home");
  gtk_box_append(box, GTK_WIDGET(back_btn));

  adw_clamp_set_child(clamp, GTK_WIDGET(box));
  return GTK_WIDGET(clamp);
}

static GtkWidget *build_home_page(NightWordWindow *self) {
  GtkBox *root = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 0));

  GtkBox *ribbon = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12));
  gtk_widget_add_css_class(GTK_WIDGET(ribbon), "nl-ribbon-bar");

  GtkBox *font_group = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 2));
  GtkBox *fmt_btns = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4));
  gtk_widget_add_css_class(GTK_WIDGET(fmt_btns), "linked");

  self->bold_btn = GTK_TOGGLE_BUTTON(gtk_toggle_button_new());
  gtk_button_set_icon_name(GTK_BUTTON(self->bold_btn), "format-text-bold-symbolic");
  gtk_accessible_update_property(GTK_ACCESSIBLE(self->bold_btn),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, "Bold", -1);
  g_signal_connect(self->bold_btn, "toggled", G_CALLBACK(on_fmt_btn_toggled), self);

  self->italic_btn = GTK_TOGGLE_BUTTON(gtk_toggle_button_new());
  gtk_button_set_icon_name(GTK_BUTTON(self->italic_btn), "format-text-italic-symbolic");
  gtk_accessible_update_property(GTK_ACCESSIBLE(self->italic_btn),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, "Italic", -1);
  g_signal_connect(self->italic_btn, "toggled", G_CALLBACK(on_fmt_btn_toggled), self);

  self->underline_btn = GTK_TOGGLE_BUTTON(gtk_toggle_button_new());
  gtk_button_set_icon_name(GTK_BUTTON(self->underline_btn), "format-text-underline-symbolic");
  gtk_accessible_update_property(GTK_ACCESSIBLE(self->underline_btn),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, "Underline", -1);
  g_signal_connect(self->underline_btn, "toggled", G_CALLBACK(on_fmt_btn_toggled), self);

  gtk_box_append(fmt_btns, GTK_WIDGET(self->bold_btn));
  gtk_box_append(fmt_btns, GTK_WIDGET(self->italic_btn));
  gtk_box_append(fmt_btns, GTK_WIDGET(self->underline_btn));

  /* PL-020: Full-contrast caption (no dim-label) so contrast >= 4.5:1 in light and dark themes */
  GtkLabel *font_lbl = GTK_LABEL(gtk_label_new("Font"));
  gtk_widget_add_css_class(GTK_WIDGET(font_lbl), "nl-group-caption");
  gtk_box_append(font_group, GTK_WIDGET(fmt_btns));
  gtk_box_append(font_group, GTK_WIDGET(font_lbl));
  gtk_box_append(ribbon, GTK_WIDGET(font_group));

  gtk_box_append(ribbon, gtk_separator_new(GTK_ORIENTATION_VERTICAL));

  GtkBox *zoom_group = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 2));
  GtkBox *zoom_row = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4));
  GtkButton *z_out = GTK_BUTTON(gtk_button_new_with_label("−"));
  gtk_accessible_update_property(GTK_ACCESSIBLE(z_out), GTK_ACCESSIBLE_PROPERTY_LABEL, "Zoom Out", -1);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(z_out), "win.zoom-out");

  self->zoom_label = GTK_LABEL(gtk_label_new("100%"));
  gtk_widget_set_size_request(GTK_WIDGET(self->zoom_label), 44, -1);

  GtkButton *z_in = GTK_BUTTON(gtk_button_new_with_label("+"));
  gtk_accessible_update_property(GTK_ACCESSIBLE(z_in), GTK_ACCESSIBLE_PROPERTY_LABEL, "Zoom In", -1);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(z_in), "win.zoom-in");

  gtk_box_append(zoom_row, GTK_WIDGET(z_out));
  gtk_box_append(zoom_row, GTK_WIDGET(self->zoom_label));
  gtk_box_append(zoom_row, GTK_WIDGET(z_in));

  GtkLabel *view_lbl = GTK_LABEL(gtk_label_new("Zoom"));
  gtk_widget_add_css_class(GTK_WIDGET(view_lbl), "nl-group-caption");
  gtk_box_append(zoom_group, GTK_WIDGET(zoom_row));
  gtk_box_append(zoom_group, GTK_WIDGET(view_lbl));
  gtk_box_append(ribbon, GTK_WIDGET(zoom_group));

  gtk_box_append(root, GTK_WIDGET(ribbon));
  gtk_box_append(root, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  self->fidelity_banner = ADW_BANNER(adw_banner_new(""));
  adw_banner_set_button_label(self->fidelity_banner, "Details");
  adw_banner_set_revealed(self->fidelity_banner, FALSE);
  g_signal_connect(self->fidelity_banner, "button-clicked", G_CALLBACK(on_banner_button_clicked), self);
  gtk_box_append(root, GTK_WIDGET(self->fidelity_banner));

  self->scroll = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  gtk_scrolled_window_set_policy(self->scroll, GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_min_content_width(self->scroll, 320);
  gtk_scrolled_window_set_min_content_height(self->scroll, 240);
  gtk_widget_set_hexpand(GTK_WIDGET(self->scroll), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(self->scroll), TRUE);

  self->canvas = NIGHT_WORD_CANVAS(night_word_canvas_new(self->bridge));
  g_signal_connect(self->canvas, "document-changed", G_CALLBACK(on_canvas_doc_changed), self);
  g_signal_connect(self->canvas, "caret-moved", G_CALLBACK(on_canvas_caret_moved), self);
  g_signal_connect(self->canvas, "format-state-changed", G_CALLBACK(on_canvas_fmt_changed), self);
  g_signal_connect(self->canvas, "bridge-error", G_CALLBACK(on_canvas_bridge_error), self);
  gtk_scrolled_window_set_child(self->scroll, GTK_WIDGET(self->canvas));
  gtk_box_append(root, GTK_WIDGET(self->scroll));

  gtk_box_append(root, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  GtkBox *status = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12));
  gtk_widget_add_css_class(GTK_WIDGET(status), "nl-status-bar");
  self->status_left = GTK_LABEL(gtk_label_new("Ln 1, Col 1  ·  Paragraphs: 1"));
  gtk_widget_set_hexpand(GTK_WIDGET(self->status_left), TRUE);
  gtk_widget_set_halign(GTK_WIDGET(self->status_left), GTK_ALIGN_START);
  self->status_right = GTK_LABEL(gtk_label_new("Format: docx (F1)"));
  gtk_widget_set_halign(GTK_WIDGET(self->status_right), GTK_ALIGN_END);
  gtk_box_append(status, GTK_WIDGET(self->status_left));
  gtk_box_append(status, GTK_WIDGET(self->status_right));
  gtk_box_append(root, GTK_WIDGET(status));

  return GTK_WIDGET(root);
}

static void night_word_window_init(NightWordWindow *self) {
  gtk_window_set_default_size(GTK_WINDOW(self), 1024, 760);
  g_signal_connect(self, "close-request", G_CALLBACK(on_close_request), self);

  static const GActionEntry entries[] = {
      {"new", act_new, NULL, NULL, NULL, {0}},
      {"open", act_open, NULL, NULL, NULL, {0}},
      {"save", act_save, NULL, NULL, NULL, {0}},
      {"save-as", act_save_as, NULL, NULL, NULL, {0}},
      {"close-doc", act_close_doc, NULL, NULL, NULL, {0}},
      {"info", act_info, NULL, NULL, NULL, {0}},
      {"undo", act_undo, NULL, NULL, NULL, {0}},
      {"redo", act_redo, NULL, NULL, NULL, {0}},
      {"cut", act_cut, NULL, NULL, NULL, {0}},
      {"copy", act_copy, NULL, NULL, NULL, {0}},
      {"paste", act_paste, NULL, NULL, NULL, {0}},
      {"select-all", act_select_all, NULL, NULL, NULL, {0}},
      {"toggle-bold", act_bold, NULL, NULL, NULL, {0}},
      {"toggle-italic", act_italic, NULL, NULL, NULL, {0}},
      {"toggle-underline", act_underline, NULL, NULL, NULL, {0}},
      {"zoom-in", act_zoom_in, NULL, NULL, NULL, {0}},
      {"zoom-out", act_zoom_out, NULL, NULL, NULL, {0}},
      {"return-home", act_return_home, NULL, NULL, NULL, {0}},
  };
  g_action_map_add_action_entries(G_ACTION_MAP(self), entries, G_N_ELEMENTS(entries), self);

  AdwToolbarView *toolbar_view = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
  AdwHeaderBar *hb = ADW_HEADER_BAR(adw_header_bar_new());

  GtkBox *qat = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4));
  self->undo_btn = GTK_BUTTON(gtk_button_new_from_icon_name("edit-undo-symbolic"));
  gtk_accessible_update_property(GTK_ACCESSIBLE(self->undo_btn), GTK_ACCESSIBLE_PROPERTY_LABEL, "Undo", -1);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(self->undo_btn), "win.undo");

  self->redo_btn = GTK_BUTTON(gtk_button_new_from_icon_name("edit-redo-symbolic"));
  gtk_accessible_update_property(GTK_ACCESSIBLE(self->redo_btn), GTK_ACCESSIBLE_PROPERTY_LABEL, "Redo", -1);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(self->redo_btn), "win.redo");

  gtk_box_append(qat, GTK_WIDGET(self->undo_btn));
  gtk_box_append(qat, GTK_WIDGET(self->redo_btn));
  adw_header_bar_pack_start(hb, GTK_WIDGET(qat));

  self->window_title = ADW_WINDOW_TITLE(adw_window_title_new("Untitled.docx", "NightWord"));
  adw_header_bar_set_title_widget(hb, GTK_WIDGET(self->window_title));

  GMenu *menu = g_menu_new();
  GMenu *sec_file = g_menu_new();
  g_menu_append(sec_file, "New", "win.new");
  g_menu_append(sec_file, "Open…", "win.open");
  g_menu_append(sec_file, "Save", "win.save");
  g_menu_append(sec_file, "Save As…", "win.save-as");
  g_menu_append(sec_file, "Close", "win.close-doc");
  g_menu_append_section(menu, NULL, G_MENU_MODEL(sec_file));

  GMenu *sec_edit = g_menu_new();
  g_menu_append(sec_edit, "Cut", "win.cut");
  g_menu_append(sec_edit, "Copy", "win.copy");
  g_menu_append(sec_edit, "Paste", "win.paste");
  g_menu_append(sec_edit, "Select All", "win.select-all");
  g_menu_append_section(menu, NULL, G_MENU_MODEL(sec_edit));

  GMenu *sec_info = g_menu_new();
  g_menu_append(sec_info, "Document Info…", "win.info");
  g_menu_append_section(menu, NULL, G_MENU_MODEL(sec_info));

  GtkMenuButton *menu_btn = GTK_MENU_BUTTON(gtk_menu_button_new());
  gtk_menu_button_set_icon_name(menu_btn, "open-menu-symbolic");
  gtk_menu_button_set_menu_model(menu_btn, G_MENU_MODEL(menu));
  gtk_menu_button_set_primary(menu_btn, TRUE);
  gtk_widget_set_tooltip_text(GTK_WIDGET(menu_btn), "Main Menu");
  gtk_accessible_update_property(GTK_ACCESSIBLE(menu_btn),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, "Main Menu", -1);
  adw_header_bar_pack_end(hb, GTK_WIDGET(menu_btn));
  g_object_unref(sec_file);
  g_object_unref(sec_edit);
  g_object_unref(sec_info);
  g_object_unref(menu);

  adw_toolbar_view_add_top_bar(toolbar_view, GTK_WIDGET(hb));

  self->view_stack = ADW_VIEW_STACK(adw_view_stack_new());
  gtk_widget_set_hexpand(GTK_WIDGET(self->view_stack), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(self->view_stack), TRUE);

  AdwViewSwitcher *switcher = ADW_VIEW_SWITCHER(adw_view_switcher_new());
  adw_view_switcher_set_stack(switcher, self->view_stack);
  adw_view_switcher_set_policy(switcher, ADW_VIEW_SWITCHER_POLICY_WIDE);

  GtkBox *tab_bar = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));
  gtk_widget_add_css_class(GTK_WIDGET(tab_bar), "nl-tab-strip");
  gtk_box_append(tab_bar, GTK_WIDGET(switcher));
  adw_toolbar_view_add_top_bar(toolbar_view, GTK_WIDGET(tab_bar));

  adw_toolbar_view_set_content(toolbar_view, GTK_WIDGET(self->view_stack));
  adw_application_window_set_content(ADW_APPLICATION_WINDOW(self), GTK_WIDGET(toolbar_view));
}

static void night_word_window_dispose(GObject *obj) {
  NightWordWindow *self = NIGHT_WORD_WINDOW(obj);
  clear_pending_action(self);
  if (self->bridge && self->doc != 0) {
    nl_bridge_doc_close(self->bridge, self->doc, NULL);
    self->doc = 0;
  }
  g_clear_object(&self->current_file);
  nl_fidelity_report_free(&self->fidelity);
  G_OBJECT_CLASS(night_word_window_parent_class)->dispose(obj);
}

static void night_word_window_class_init(NightWordWindowClass *klass) {
  GObjectClass *obj_class = G_OBJECT_CLASS(klass);
  obj_class->dispose = night_word_window_dispose;
}

GtkWidget *night_word_window_new(AdwApplication *app, NlBridge *bridge) {
  NightWordWindow *self = g_object_new(NIGHT_WORD_TYPE_WINDOW, "application", app, NULL);
  self->bridge = bridge;

  AdwViewStackPage *file_page = adw_view_stack_add_titled_with_icon(
      self->view_stack, build_backstage_page(self), "file", "File", "document-open-symbolic");
  (void)file_page;
  /* PL-020: Neutral icon for Home tab (not Bold glyph) */
  AdwViewStackPage *home_page = adw_view_stack_add_titled_with_icon(
      self->view_stack, build_home_page(self), "home", "Home", "document-edit-symbolic");
  (void)home_page;
  adw_view_stack_set_visible_child_name(self->view_stack, "home");

  register_shortcuts_from_bridge(self);
  night_word_window_new_document(self);
  gtk_widget_grab_focus(GTK_WIDGET(self->canvas));
  return GTK_WIDGET(self);
}

bool night_word_window_has_pending_prompt(NightWordWindow *self) {
  return self->prompt_open;
}

GtkWidget *night_word_window_get_canvas(NightWordWindow *self) {
  return GTK_WIDGET(self->canvas);
}

uint64_t night_word_window_get_doc(NightWordWindow *self) {
  return self->doc;
}

const char *night_word_window_get_banner_title(NightWordWindow *self) {
  return adw_banner_get_title(self->fidelity_banner);
}

#ifdef NIGHTLIFE_ENABLE_TEST_HOOKS
bool night_word_window_test_insert_and_save(NightWordWindow *self,
                                            const char *insert_text,
                                            bool apply_bold,
                                            const char *save_path,
                                            GError **error) {
  if (apply_bold) {
    if (!night_word_canvas_toggle_format(self->canvas, NL_FORMAT_BOLD, error)) return false;
  }
  if (insert_text && *insert_text) {
    if (!night_word_canvas_insert_text_at_caret(self->canvas, insert_text, error)) return false;
  }
  if (save_path && *save_path) {
    if (!night_word_window_save_to_path(self, save_path, error)) return false;
  }
  return true;
}
#endif
