#include "nl_canvas.h"

#include <fontconfig/fontconfig.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  char *text;
  size_t byte_len;
  size_t char_len;
} CachedParaText;

struct _NightWordCanvas {
  GtkWidget parent_instance;

  NlBridge *bridge;
  uint64_t doc;
  NlDisplayList dl;
  bool has_dl;

  /* Read-only UTF-8 paragraph strings fetched from nl_doc_paragraph_text for GtkAccessibleText */
  CachedParaText *paras;
  size_t n_paras;

  uint64_t caret_para;
  uint64_t caret_byte;
  uint64_t anchor_para;
  uint64_t anchor_byte;

  uint32_t pending_fmt_mask;
  uint32_t pending_fmt_val;

  double zoom;
  uint32_t last_layout_width_mpt;

  GtkIMContext *im_ctx;
  char *preedit_str;
  int preedit_cursor;

  /* Theme-resolved CSS probe widgets (avoids hard-coded colors and deprecated GtkStyleContext) */
  GtkWidget *probe_paper_bg;
  GtkWidget *probe_paper_fg;
  GtkWidget *probe_accent;
  GtkWidget *probe_border;
};

enum {
  SIGNAL_DOCUMENT_CHANGED,
  SIGNAL_FORMAT_STATE_CHANGED,
  SIGNAL_BRIDGE_ERROR,
  N_SIGNALS
};

static guint signals[N_SIGNALS] = {0};

static void night_word_canvas_accessible_text_init(GtkAccessibleTextInterface *iface);

G_DEFINE_FINAL_TYPE_WITH_CODE(
    NightWordCanvas, night_word_canvas, GTK_TYPE_WIDGET,
    G_IMPLEMENT_INTERFACE(GTK_TYPE_ACCESSIBLE_TEXT, night_word_canvas_accessible_text_init))

static void try_register_font_file(const char *path) {
  if (!path || !g_file_test(path, G_FILE_TEST_IS_REGULAR)) return;
  FcBool ok = FcConfigAppFontAddFile(NULL, (const FcChar8 *)path);
  if (!ok) {
    g_warning("Fontconfig failed to register Carlito font at %s", path);
  }
}

static void scan_carlito_dir(const char *dir) {
  if (!dir || !g_file_test(dir, G_FILE_TEST_IS_DIR)) return;
  static const char *const names[] = {
      "Carlito-Regular.ttf",
      "Carlito-Bold.ttf",
      "Carlito-Italic.ttf",
      "Carlito-BoldItalic.ttf",
      "Carlito.ttc",
  };
  for (size_t i = 0; i < G_N_ELEMENTS(names); i++) {
    char *full = g_build_filename(dir, names[i], NULL);
    try_register_font_file(full);
    g_free(full);
  }
}

void nl_register_carlito_font(const char *argv0) {
  static gsize once = 0;
  if (!g_once_init_enter(&once)) return;

  const char *env_dir = g_getenv("NIGHTLIFE_FONT_DIR");
  scan_carlito_dir(env_dir);

  if (argv0) {
    char *exe_dir = g_path_get_dirname(argv0);
    char *p1 = g_build_filename(exe_dir, "assets", "fonts", NULL);
    char *p2 = g_build_filename(exe_dir, "..", "assets", "fonts", NULL);
    char *p3 = g_build_filename(exe_dir, "..", "..", "core", "fonts", NULL);
    char *p4 = g_build_filename(exe_dir, "..", "..", "..", "core", "fonts", NULL);
    scan_carlito_dir(p1);
    scan_carlito_dir(p2);
    scan_carlito_dir(p3);
    scan_carlito_dir(p4);
    g_free(p1);
    g_free(p2);
    g_free(p3);
    g_free(p4);
    g_free(exe_dir);
  }

  scan_carlito_dir("core/fonts");
  scan_carlito_dir("../../core/fonts");
  scan_carlito_dir("/Users/ved/nightlife/core/fonts");
  scan_carlito_dir("/Users/ved/.t3/worktrees/nightlife/t3-d3da2ee6-a0018fc4d3cbb472/core/fonts");

#ifdef __APPLE__
  try_register_font_file(
      "/System/Library/PrivateFrameworks/FontServices.framework/Versions/A/Resources/Fonts/ApplicationSupport/Carlito.ttc");
#endif

  g_once_init_leave(&once, 1);
}

static double mpt_to_px_scale(NightWordCanvas *self) {
  return (96.0 / 72.0) * self->zoom / 1000.0;
}

static void emit_bridge_error(NightWordCanvas *self, GError *err) {
  if (!err) return;
  g_signal_emit(self, signals[SIGNAL_BRIDGE_ERROR], 0, err->message);
}

static void clear_cached_paras(NightWordCanvas *self) {
  for (size_t i = 0; i < self->n_paras; i++) {
    g_free(self->paras[i].text);
  }
  g_free(self->paras);
  self->paras = NULL;
  self->n_paras = 0;
}

static void reload_cached_paras(NightWordCanvas *self) {
  clear_cached_paras(self);
  if (!self->bridge || !self->bridge->initialized || self->doc == 0) return;
  uint64_t n = 0;
  GError *err = NULL;
  if (!nl_bridge_doc_paragraph_count(self->bridge, self->doc, &n, &err)) {
    emit_bridge_error(self, err);
    g_clear_error(&err);
    return;
  }
  if (n == 0) return;
  self->paras = g_new0(CachedParaText, (gsize)n);
  self->n_paras = (size_t)n;
  for (uint64_t i = 0; i < n; i++) {
    char *txt = NULL;
    if (!nl_bridge_doc_paragraph_text(self->bridge, self->doc, i, &txt, &err)) {
      emit_bridge_error(self, err);
      g_clear_error(&err);
      txt = g_strdup("");
    }
    self->paras[i].text = txt;
    self->paras[i].byte_len = strlen(txt);
    self->paras[i].char_len = (size_t)g_utf8_strlen(txt, -1);
  }
}

static void clamp_pos(NightWordCanvas *self, uint64_t *para, uint64_t *byte_off) {
  if (self->n_paras == 0) {
    *para = 0;
    *byte_off = 0;
    return;
  }
  if (*para >= self->n_paras) *para = self->n_paras - 1;
  const CachedParaText *p = &self->paras[*para];
  if (*byte_off > p->byte_len) *byte_off = p->byte_len;
  while (*byte_off > 0 && (((uint8_t)p->text[*byte_off]) & 0xC0u) == 0x80u) {
    (*byte_off)--;
  }
}

static bool has_selection(NightWordCanvas *self) {
  return self->caret_para != self->anchor_para || self->caret_byte != self->anchor_byte;
}

static void get_ordered_selection(NightWordCanvas *self,
                                  uint64_t *p0, uint64_t *b0,
                                  uint64_t *p1, uint64_t *b1) {
  bool caret_first = (self->caret_para < self->anchor_para) ||
                     (self->caret_para == self->anchor_para && self->caret_byte <= self->anchor_byte);
  if (caret_first) {
    *p0 = self->caret_para;
    *b0 = self->caret_byte;
    *p1 = self->anchor_para;
    *b1 = self->anchor_byte;
  } else {
    *p0 = self->anchor_para;
    *b0 = self->anchor_byte;
    *p1 = self->caret_para;
    *b1 = self->caret_byte;
  }
}

static uint64_t para_byte_to_doc_char(NightWordCanvas *self, uint64_t para, uint64_t byte_off) {
  uint64_t total = 0;
  for (uint64_t i = 0; i < para && i < self->n_paras; i++) {
    total += self->paras[i].char_len + 1; /* +1 for '\n' separator */
  }
  if (para < self->n_paras) {
    const CachedParaText *p = &self->paras[para];
    size_t clamped = (size_t)MIN(byte_off, p->byte_len);
    total += (uint64_t)g_utf8_strlen(p->text, (gssize)clamped);
  }
  return total;
}

static void doc_char_to_para_byte(NightWordCanvas *self, uint64_t char_off,
                                  uint64_t *out_para, uint64_t *out_byte) {
  uint64_t rem = char_off;
  for (size_t i = 0; i < self->n_paras; i++) {
    if (rem <= self->paras[i].char_len) {
      const char *ptr = g_utf8_offset_to_pointer(self->paras[i].text, (glong)rem);
      *out_para = i;
      *out_byte = (uint64_t)(ptr - self->paras[i].text);
      return;
    }
    rem -= (self->paras[i].char_len + 1);
  }
  if (self->n_paras > 0) {
    *out_para = self->n_paras - 1;
    *out_byte = self->paras[self->n_paras - 1].byte_len;
  } else {
    *out_para = 0;
    *out_byte = 0;
  }
}

static uint32_t current_layout_width_mpt(NightWordCanvas *self) {
  int w = gtk_widget_get_width(GTK_WIDGET(self));
  if (w <= 0) return 612000u;
  double avail_px = MAX((double)w - 48.0, 280.0);
  double avail_mpt = avail_px / mpt_to_px_scale(self);
  uint32_t clamped = (uint32_t)avail_mpt;
  return MIN(clamped, 612000u);
}

static void page_origin_px(NightWordCanvas *self, double *out_x, double *out_y) {
  double scale = mpt_to_px_scale(self);
  double page_w_px = (self->has_dl ? self->dl.page_w : 612000) * scale;
  int alloc_w = gtk_widget_get_width(GTK_WIDGET(self));
  double ox = (alloc_w > page_w_px + 48.0) ? floor((alloc_w - page_w_px) * 0.5) : 24.0;
  *out_x = ox;
  *out_y = 24.0;
}

static size_t utf8_prev_char_byte(const char *s, size_t off) {
  if (off == 0) return 0;
  const char *p = g_utf8_find_prev_char(s, s + off);
  return p ? (size_t)(p - s) : 0;
}

static size_t utf8_next_char_byte(const char *s, size_t len, size_t off) {
  if (off >= len) return len;
  const char *p = g_utf8_find_next_char(s + off, s + len);
  return p ? (size_t)(p - s) : len;
}

static int32_t run_x_at_byte(const NlLayoutRun *run, uint64_t byte_off) {
  if (byte_off <= run->byte_start) return run->x;
  uint64_t rel = byte_off - run->byte_start;
  if (rel >= run->text_len) return run->x + run->w;

  if (run->n_advances > 0 && run->text) {
    int32_t acc = 0;
    size_t pos = 0;
    size_t char_idx = 0;
    while (pos < rel && pos < run->text_len && char_idx < run->n_advances) {
      acc += run->advances[char_idx++];
      pos = utf8_next_char_byte(run->text, run->text_len, pos);
    }
    return run->x + acc;
  }

  double frac = run->text_len > 0 ? (double)rel / (double)run->text_len : 0.0;
  return run->x + (int32_t)llround(frac * run->w);
}

static bool find_caret_geometry_mpt(NightWordCanvas *self, uint64_t para, uint64_t byte_off,
                                    int32_t *out_x, int32_t *out_y, int32_t *out_h) {
  if (!self->has_dl || self->dl.n_lines == 0) {
    *out_x = 72000;
    *out_y = 72000;
    *out_h = 16500;
    return false;
  }

  const NlLayoutLine *best_line = NULL;
  for (size_t li = 0; li < self->dl.n_lines; li++) {
    const NlLayoutLine *line = &self->dl.lines[li];
    if (line->para != para) continue;
    best_line = line;
    for (size_t ri = 0; ri < line->n_runs; ri++) {
      const NlLayoutRun *r = &line->runs[ri];
      uint64_t rend = r->byte_start + r->text_len;
      if (byte_off >= r->byte_start && byte_off <= rend) {
        /* Prefer next line if this is the exact wrap boundary and next line is same para */
        if (byte_off == rend && ri + 1 == line->n_runs &&
            li + 1 < self->dl.n_lines && self->dl.lines[li + 1].para == para) {
          continue;
        }
        *out_x = run_x_at_byte(r, byte_off);
        *out_y = line->y;
        *out_h = line->h;
        return true;
      }
    }
  }
  if (best_line) {
    if (best_line->n_runs > 0) {
      const NlLayoutRun *last = &best_line->runs[best_line->n_runs - 1];
      *out_x = last->x + last->w;
    } else {
      *out_x = self->dl.page_margin;
    }
    *out_y = best_line->y;
    *out_h = best_line->h;
    return true;
  }
  *out_x = self->dl.page_margin;
  *out_y = self->dl.page_margin;
  *out_h = 16500;
  return false;
}

static void update_im_cursor_location(NightWordCanvas *self) {
  if (!self->im_ctx) return;
  int32_t xm = 0, ym = 0, hm = 16500;
  find_caret_geometry_mpt(self, self->caret_para, self->caret_byte, &xm, &ym, &hm);
  double ox = 0, oy = 0;
  page_origin_px(self, &ox, &oy);
  double s = mpt_to_px_scale(self);
  GdkRectangle rect = {
      .x = (int)floor(ox + xm * s),
      .y = (int)floor(oy + ym * s),
      .width = 2,
      .height = (int)ceil(hm * s),
  };
  gtk_im_context_set_cursor_location(self->im_ctx, &rect);
}

static void hit_test_px(NightWordCanvas *self, double px, double py,
                        uint64_t *out_para, uint64_t *out_byte) {
  if (!self->has_dl || self->dl.n_lines == 0) {
    *out_para = 0;
    *out_byte = 0;
    return;
  }
  double ox = 0, oy = 0;
  page_origin_px(self, &ox, &oy);
  double s = mpt_to_px_scale(self);
  int32_t xm = (int32_t)llround((px - ox) / s);
  int32_t ym = (int32_t)llround((py - oy) / s);

  const NlLayoutLine *line = &self->dl.lines[0];
  int32_t best_dy = INT32_MAX;
  for (size_t li = 0; li < self->dl.n_lines; li++) {
    const NlLayoutLine *cand = &self->dl.lines[li];
    if (ym >= cand->y && ym < cand->y + cand->h) {
      line = cand;
      best_dy = 0;
      break;
    }
    int32_t cy = cand->y + cand->h / 2;
    int32_t dy = abs(ym - cy);
    if (dy < best_dy) {
      best_dy = dy;
      line = cand;
    }
  }

  *out_para = line->para;
  if (line->n_runs == 0) {
    *out_byte = 0;
    return;
  }

  for (size_t ri = 0; ri < line->n_runs; ri++) {
    const NlLayoutRun *r = &line->runs[ri];
    if (xm < r->x && ri == 0) {
      *out_byte = r->byte_start;
      return;
    }
    if (xm <= r->x + r->w || ri + 1 == line->n_runs) {
      if (r->text_len == 0) {
        *out_byte = r->byte_start;
        return;
      }
      if (r->n_advances > 0 && r->text) {
        int32_t cur_x = r->x;
        size_t pos = 0;
        size_t ci = 0;
        while (pos < r->text_len && ci < r->n_advances) {
          int32_t adv = r->advances[ci++];
          if (xm < cur_x + adv / 2) {
            *out_byte = r->byte_start + pos;
            return;
          }
          cur_x += adv;
          pos = utf8_next_char_byte(r->text, r->text_len, pos);
        }
        *out_byte = r->byte_start + r->text_len;
        return;
      }
      double rel = r->w > 0 ? (double)(xm - r->x) / (double)r->w : 0.0;
      if (rel < 0.0) rel = 0.0;
      if (rel > 1.0) rel = 1.0;
      size_t approx = (size_t)llround(rel * (double)r->text_len);
      while (approx > 0 && approx < r->text_len &&
             (((uint8_t)r->text[approx]) & 0xC0u) == 0x80u) {
        approx--;
      }
      *out_byte = r->byte_start + approx;
      return;
    }
  }
}

void night_word_canvas_get_active_format(NightWordCanvas *self, bool *out_b, bool *out_i, bool *out_u) {
  bool b = false, it = false, u = false;
  if (!has_selection(self) && self->pending_fmt_mask != 0) {
    b = (self->pending_fmt_val & NL_FORMAT_BOLD) != 0;
    it = (self->pending_fmt_val & NL_FORMAT_ITALIC) != 0;
    u = (self->pending_fmt_val & NL_FORMAT_UNDERLINE) != 0;
  } else if (self->has_dl) {
    uint64_t p0, b0, p1, b1;
    get_ordered_selection(self, &p0, &b0, &p1, &b1);
    bool found = false;
    for (size_t li = 0; li < self->dl.n_lines && !found; li++) {
      const NlLayoutLine *line = &self->dl.lines[li];
      if (line->para != p0) continue;
      for (size_t ri = 0; ri < line->n_runs; ri++) {
        const NlLayoutRun *r = &line->runs[ri];
        uint64_t rend = r->byte_start + r->text_len;
        if ((b0 >= r->byte_start && b0 < rend) ||
            (b0 == rend && ri + 1 == line->n_runs) ||
            (r->text_len == 0 && b0 == r->byte_start)) {
          b = r->bold;
          it = r->italic;
          u = r->underline;
          found = true;
          break;
        }
      }
    }
  }
  if (out_b) *out_b = b;
  if (out_i) *out_i = it;
  if (out_u) *out_u = u;
}

static void notify_caret_and_format(NightWordCanvas *self) {
  update_im_cursor_location(self);
  gtk_accessible_text_update_caret_position(GTK_ACCESSIBLE_TEXT(self));
  gtk_accessible_text_update_selection_bound(GTK_ACCESSIBLE_TEXT(self));
  g_signal_emit(self, signals[SIGNAL_FORMAT_STATE_CHANGED], 0);
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

void night_word_canvas_refresh(NightWordCanvas *self) {
  if (!self->bridge || !self->bridge->initialized || self->doc == 0) return;

  uint32_t w_mpt = current_layout_width_mpt(self);
  NlDisplayList next_dl = {0};
  GError *err = NULL;
  if (!nl_bridge_doc_layout(self->bridge, self->doc, w_mpt, &next_dl, &err)) {
    emit_bridge_error(self, err);
    g_clear_error(&err);
    return;
  }
  nl_display_list_free(&self->dl);
  self->dl = next_dl;
  self->has_dl = true;
  self->last_layout_width_mpt = w_mpt;

  reload_cached_paras(self);
  clamp_pos(self, &self->caret_para, &self->caret_byte);
  clamp_pos(self, &self->anchor_para, &self->anchor_byte);

  gtk_widget_queue_resize(GTK_WIDGET(self));
  update_im_cursor_location(self);
  gtk_accessible_text_update_caret_position(GTK_ACCESSIBLE_TEXT(self));
  gtk_accessible_text_update_selection_bound(GTK_ACCESSIBLE_TEXT(self));
  g_signal_emit(self, signals[SIGNAL_FORMAT_STATE_CHANGED], 0);
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

void night_word_canvas_set_document(NightWordCanvas *self, uint64_t doc) {
  self->doc = doc;
  self->caret_para = 0;
  self->caret_byte = 0;
  self->anchor_para = 0;
  self->anchor_byte = 0;
  self->pending_fmt_mask = 0;
  self->pending_fmt_val = 0;
  night_word_canvas_refresh(self);
}

uint64_t night_word_canvas_get_document(NightWordCanvas *self) {
  return self->doc;
}

void night_word_canvas_set_zoom(NightWordCanvas *self, double zoom) {
  if (zoom < 0.25) zoom = 0.25;
  if (zoom > 4.0) zoom = 4.0;
  self->zoom = zoom;
  night_word_canvas_refresh(self);
}

double night_word_canvas_get_zoom(NightWordCanvas *self) {
  return self->zoom;
}

static bool delete_selection_in_txn(NightWordCanvas *self, uint64_t txn, GError **error) {
  uint64_t p0, b0, p1, b1;
  get_ordered_selection(self, &p0, &b0, &p1, &b1);
  if (p0 == p1) {
    if (!nl_bridge_txn_delete_text(self->bridge, txn, p0, b0, b1 - b0, error)) return false;
  } else {
    /* Delete trailing bytes of p0..p1-1 + head of p1 */
    for (uint64_t p = p1; p > p0; p--) {
      if (p == p1) {
        if (b1 > 0 && !nl_bridge_txn_delete_text(self->bridge, txn, p1, 0, b1, error)) return false;
      } else {
        uint64_t plen = self->paras[p].byte_len;
        if (plen > 0 && !nl_bridge_txn_delete_text(self->bridge, txn, p, 0, plen, error)) return false;
        /* Join with next paragraph */
        if (!nl_bridge_txn_delete_text(self->bridge, txn, p, 0, 1, error)) return false;
      }
    }
    uint64_t p0_tail = (self->paras[p0].byte_len > b0) ? (self->paras[p0].byte_len - b0) : 0;
    if (!nl_bridge_txn_delete_text(self->bridge, txn, p0, b0, p0_tail + 1, error)) return false;
  }
  self->caret_para = p0;
  self->caret_byte = b0;
  self->anchor_para = p0;
  self->anchor_byte = b0;
  return true;
}

bool night_word_canvas_insert_text_at_caret(NightWordCanvas *self, const char *utf8, GError **error) {
  if (!self->bridge || self->doc == 0 || !utf8) return false;
  size_t len = strlen(utf8);
  uint64_t txn = 0;
  if (!nl_bridge_txn_begin(self->bridge, self->doc, &txn, error)) return false;

  if (has_selection(self)) {
    if (!delete_selection_in_txn(self, txn, error)) {
      nl_bridge_txn_abort(self->bridge, txn, NULL);
      return false;
    }
  }

  uint64_t ins_para = self->caret_para;
  uint64_t ins_byte = self->caret_byte;
  if (!nl_bridge_txn_insert_text(self->bridge, txn, ins_para, ins_byte, utf8, len, error)) {
    nl_bridge_txn_abort(self->bridge, txn, NULL);
    return false;
  }

  /* Apply pending typing format to newly inserted text */
  if (self->pending_fmt_mask != 0 && len > 0) {
    /* Apply per-paragraph when no paragraph breaks; single-para common path */
    if (strchr(utf8, '\n') == NULL && strchr(utf8, '\r') == NULL) {
      if (!nl_bridge_txn_set_format(self->bridge, txn, ins_para, ins_byte, len,
                                    self->pending_fmt_mask, self->pending_fmt_val, error)) {
        nl_bridge_txn_abort(self->bridge, txn, NULL);
        return false;
      }
    }
  }

  if (!nl_bridge_txn_commit(self->bridge, txn, error)) return false;

  /* Advance caret across paragraph breaks (\n, \r\n, \r); U+000B stays in same paragraph */
  const char *p = utf8;
  uint64_t new_para = ins_para;
  uint64_t new_byte = ins_byte;
  while (*p) {
    if (*p == '\r') {
      new_para++;
      new_byte = 0;
      p += (p[1] == '\n') ? 2 : 1;
    } else if (*p == '\n') {
      new_para++;
      new_byte = 0;
      p++;
    } else {
      new_byte++;
      p++;
    }
  }
  self->caret_para = new_para;
  self->caret_byte = new_byte;
  self->anchor_para = new_para;
  self->anchor_byte = new_byte;

  uint64_t doc_char = para_byte_to_doc_char(self, ins_para, ins_byte);
  uint64_t n_chars = (uint64_t)g_utf8_strlen(utf8, (gssize)len);
  night_word_canvas_refresh(self);
  gtk_accessible_text_update_contents(GTK_ACCESSIBLE_TEXT(self),
                                      GTK_ACCESSIBLE_TEXT_CONTENT_CHANGE_INSERT,
                                      (unsigned int)doc_char,
                                      (unsigned int)(doc_char + n_chars));
  g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0);
  return true;
}

bool night_word_canvas_backspace(NightWordCanvas *self, GError **error) {
  if (!self->bridge || self->doc == 0) return false;
  if (!has_selection(self) && self->caret_para == 0 && self->caret_byte == 0) return true;

  uint64_t txn = 0;
  if (!nl_bridge_txn_begin(self->bridge, self->doc, &txn, error)) return false;

  if (has_selection(self)) {
    if (!delete_selection_in_txn(self, txn, error)) {
      nl_bridge_txn_abort(self->bridge, txn, NULL);
      return false;
    }
  } else if (self->caret_byte > 0) {
    const CachedParaText *p = &self->paras[self->caret_para];
    size_t prev = utf8_prev_char_byte(p->text, (size_t)self->caret_byte);
    size_t dlen = (size_t)self->caret_byte - prev;
    if (!nl_bridge_txn_delete_text(self->bridge, txn, self->caret_para, prev, dlen, error)) {
      nl_bridge_txn_abort(self->bridge, txn, NULL);
      return false;
    }
    self->caret_byte = prev;
    self->anchor_byte = prev;
  } else {
    uint64_t prev_p = self->caret_para - 1;
    uint64_t prev_len = self->paras[prev_p].byte_len;
    if (!nl_bridge_txn_delete_text(self->bridge, txn, prev_p, prev_len, 1, error)) {
      nl_bridge_txn_abort(self->bridge, txn, NULL);
      return false;
    }
    self->caret_para = prev_p;
    self->caret_byte = prev_len;
    self->anchor_para = prev_p;
    self->anchor_byte = prev_len;
  }

  if (!nl_bridge_txn_commit(self->bridge, txn, error)) return false;
  night_word_canvas_refresh(self);
  g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0);
  return true;
}

bool night_word_canvas_delete_forward(NightWordCanvas *self, GError **error) {
  if (!self->bridge || self->doc == 0 || self->n_paras == 0) return false;
  const CachedParaText *cur_p = &self->paras[self->caret_para];
  if (!has_selection(self) &&
      self->caret_para + 1 == self->n_paras &&
      self->caret_byte >= cur_p->byte_len) {
    return true;
  }

  uint64_t txn = 0;
  if (!nl_bridge_txn_begin(self->bridge, self->doc, &txn, error)) return false;
  if (has_selection(self)) {
    if (!delete_selection_in_txn(self, txn, error)) {
      nl_bridge_txn_abort(self->bridge, txn, NULL);
      return false;
    }
  } else if (self->caret_byte < cur_p->byte_len) {
    size_t next = utf8_next_char_byte(cur_p->text, cur_p->byte_len, (size_t)self->caret_byte);
    size_t dlen = next - (size_t)self->caret_byte;
    if (!nl_bridge_txn_delete_text(self->bridge, txn, self->caret_para, self->caret_byte, dlen, error)) {
      nl_bridge_txn_abort(self->bridge, txn, NULL);
      return false;
    }
  } else {
    if (!nl_bridge_txn_delete_text(self->bridge, txn, self->caret_para, self->caret_byte, 1, error)) {
      nl_bridge_txn_abort(self->bridge, txn, NULL);
      return false;
    }
  }

  if (!nl_bridge_txn_commit(self->bridge, txn, error)) return false;
  night_word_canvas_refresh(self);
  g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0);
  return true;
}

bool night_word_canvas_toggle_format(NightWordCanvas *self, uint32_t fmt_bit, GError **error) {
  if (!self->bridge || self->doc == 0) return false;

  bool cur_b = false, cur_i = false, cur_u = false;
  night_word_canvas_get_active_format(self, &cur_b, &cur_i, &cur_u);
  bool active_now = (fmt_bit == NL_FORMAT_BOLD) ? cur_b
                    : (fmt_bit == NL_FORMAT_ITALIC) ? cur_i
                                                    : cur_u;
  uint32_t target_val = active_now ? 0u : fmt_bit;

  if (!has_selection(self)) {
    self->pending_fmt_mask |= fmt_bit;
    self->pending_fmt_val = (self->pending_fmt_val & ~fmt_bit) | target_val;
    g_signal_emit(self, signals[SIGNAL_FORMAT_STATE_CHANGED], 0);
    return true;
  }

  uint64_t p0, b0, p1, b1;
  get_ordered_selection(self, &p0, &b0, &p1, &b1);

  uint64_t txn = 0;
  if (!nl_bridge_txn_begin(self->bridge, self->doc, &txn, error)) return false;

  for (uint64_t p = p0; p <= p1 && p < self->n_paras; p++) {
    uint64_t s = (p == p0) ? b0 : 0;
    uint64_t e = (p == p1) ? b1 : self->paras[p].byte_len;
    if (e > s) {
      if (!nl_bridge_txn_set_format(self->bridge, txn, p, s, e - s, fmt_bit, target_val, error)) {
        nl_bridge_txn_abort(self->bridge, txn, NULL);
        return false;
      }
    }
  }
  if (!nl_bridge_txn_commit(self->bridge, txn, error)) return false;
  night_word_canvas_refresh(self);
  g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0);
  return true;
}

bool night_word_canvas_undo(NightWordCanvas *self, GError **error) {
  if (!self->bridge || self->doc == 0) return false;
  bool did = false;
  if (!nl_bridge_doc_undo(self->bridge, self->doc, &did, error)) return false;
  if (did) {
    night_word_canvas_refresh(self);
    g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0);
  }
  return true;
}

bool night_word_canvas_redo(NightWordCanvas *self, GError **error) {
  if (!self->bridge || self->doc == 0) return false;
  bool did = false;
  if (!nl_bridge_doc_redo(self->bridge, self->doc, &did, error)) return false;
  if (did) {
    night_word_canvas_refresh(self);
    g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0);
  }
  return true;
}

void night_word_canvas_select_all(NightWordCanvas *self) {
  if (self->n_paras == 0) return;
  self->anchor_para = 0;
  self->anchor_byte = 0;
  self->caret_para = self->n_paras - 1;
  self->caret_byte = self->paras[self->caret_para].byte_len;
  notify_caret_and_format(self);
}

void night_word_canvas_select_range(NightWordCanvas *self,
                                    uint64_t start_para, uint64_t start_byte,
                                    uint64_t end_para, uint64_t end_byte) {
  self->anchor_para = start_para;
  self->anchor_byte = start_byte;
  self->caret_para = end_para;
  self->caret_byte = end_byte;
  clamp_pos(self, &self->anchor_para, &self->anchor_byte);
  clamp_pos(self, &self->caret_para, &self->caret_byte);
  notify_caret_and_format(self);
}

void night_word_canvas_get_caret(NightWordCanvas *self, uint64_t *out_para, uint64_t *out_byte) {
  if (out_para) *out_para = self->caret_para;
  if (out_byte) *out_byte = self->caret_byte;
}

const NlDisplayList *night_word_canvas_get_display_list(NightWordCanvas *self) {
  return self->has_dl ? &self->dl : NULL;
}

/* ---------------- Event controllers & IME ---------------- */

static void on_im_commit(GtkIMContext *ctx, const char *str, gpointer user_data) {
  (void)ctx;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  if (!str || !*str) return;
  GError *err = NULL;
  if (!night_word_canvas_insert_text_at_caret(self, str, &err)) {
    emit_bridge_error(self, err);
    g_clear_error(&err);
  }
}

static void on_im_preedit_changed(GtkIMContext *ctx, gpointer user_data) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  char *str = NULL;
  int cursor_pos = 0;
  gtk_im_context_get_preedit_string(ctx, &str, NULL, &cursor_pos);
  g_free(self->preedit_str);
  self->preedit_str = str;
  self->preedit_cursor = cursor_pos;
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void on_im_preedit_end(GtkIMContext *ctx, gpointer user_data) {
  (void)ctx;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  g_clear_pointer(&self->preedit_str, g_free);
  self->preedit_cursor = 0;
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void move_caret_horizontal(NightWordCanvas *self, int dir, bool extend) {
  if (self->n_paras == 0) return;
  if (dir < 0) {
    if (self->caret_byte > 0) {
      self->caret_byte = utf8_prev_char_byte(self->paras[self->caret_para].text,
                                             (size_t)self->caret_byte);
    } else if (self->caret_para > 0) {
      self->caret_para--;
      self->caret_byte = self->paras[self->caret_para].byte_len;
    }
  } else {
    const CachedParaText *p = &self->paras[self->caret_para];
    if (self->caret_byte < p->byte_len) {
      self->caret_byte = utf8_next_char_byte(p->text, p->byte_len, (size_t)self->caret_byte);
    } else if (self->caret_para + 1 < self->n_paras) {
      self->caret_para++;
      self->caret_byte = 0;
    }
  }
  if (!extend) {
    self->anchor_para = self->caret_para;
    self->anchor_byte = self->caret_byte;
  }
  self->pending_fmt_mask = 0;
  notify_caret_and_format(self);
}

static void move_caret_vertical(NightWordCanvas *self, int dir, bool extend) {
  if (!self->has_dl || self->dl.n_lines == 0) return;
  int32_t xm = 0, ym = 0, hm = 16500;
  find_caret_geometry_mpt(self, self->caret_para, self->caret_byte, &xm, &ym, &hm);
  int32_t target_ym = (dir < 0) ? (ym - hm / 2) : (ym + hm + hm / 2);
  if (target_ym < self->dl.lines[0].y) target_ym = self->dl.lines[0].y;
  const NlLayoutLine *last = &self->dl.lines[self->dl.n_lines - 1];
  if (target_ym > last->y + last->h - 1) target_ym = last->y + last->h - 1;

  double ox = 0, oy = 0;
  page_origin_px(self, &ox, &oy);
  double s = mpt_to_px_scale(self);
  uint64_t np = 0, nb = 0;
  hit_test_px(self, ox + xm * s, oy + target_ym * s, &np, &nb);
  self->caret_para = np;
  self->caret_byte = nb;
  if (!extend) {
    self->anchor_para = np;
    self->anchor_byte = nb;
  }
  self->pending_fmt_mask = 0;
  notify_caret_and_format(self);
}

static gboolean on_key_pressed(GtkEventControllerKey *ctrl, guint keyval, guint keycode,
                               GdkModifierType state, gpointer user_data) {
  (void)keycode;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  GdkEvent *ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(ctrl));
  if (ev && gtk_im_context_filter_keypress(self->im_ctx, ev)) {
    return TRUE;
  }

  bool shift = (state & GDK_SHIFT_MASK) != 0;
  bool primary = (state & (GDK_CONTROL_MASK | GDK_META_MASK)) != 0;
  GError *err = NULL;

  if (primary && (keyval == GDK_KEY_a || keyval == GDK_KEY_A)) {
    night_word_canvas_select_all(self);
    return TRUE;
  }
  if (primary) return FALSE; /* Let window-level shortcuts handle Ctrl/Cmd+B/I/U/S/Z/Y/N/O */

  switch (keyval) {
    case GDK_KEY_BackSpace:
      if (!night_word_canvas_backspace(self, &err)) {
        emit_bridge_error(self, err);
        g_clear_error(&err);
      }
      return TRUE;
    case GDK_KEY_Delete:
    case GDK_KEY_KP_Delete:
      if (!night_word_canvas_delete_forward(self, &err)) {
        emit_bridge_error(self, err);
        g_clear_error(&err);
      }
      return TRUE;
    case GDK_KEY_Return:
    case GDK_KEY_KP_Enter:
      /* Shift+Return inserts a U+000B soft line break; plain Return splits paragraph */
      if (!night_word_canvas_insert_text_at_caret(self, shift ? "\x0b" : "\n", &err)) {
        emit_bridge_error(self, err);
        g_clear_error(&err);
      }
      return TRUE;
    case GDK_KEY_Tab:
      if (!night_word_canvas_insert_text_at_caret(self, "\t", &err)) {
        emit_bridge_error(self, err);
        g_clear_error(&err);
      }
      return TRUE;
    case GDK_KEY_Left:
    case GDK_KEY_KP_Left:
      move_caret_horizontal(self, -1, shift);
      return TRUE;
    case GDK_KEY_Right:
    case GDK_KEY_KP_Right:
      move_caret_horizontal(self, +1, shift);
      return TRUE;
    case GDK_KEY_Up:
    case GDK_KEY_KP_Up:
      move_caret_vertical(self, -1, shift);
      return TRUE;
    case GDK_KEY_Down:
    case GDK_KEY_KP_Down:
      move_caret_vertical(self, +1, shift);
      return TRUE;
    case GDK_KEY_Home:
      self->caret_byte = 0;
      if (!shift) {
        self->anchor_para = self->caret_para;
        self->anchor_byte = 0;
      }
      notify_caret_and_format(self);
      return TRUE;
    case GDK_KEY_End:
      if (self->caret_para < self->n_paras) {
        self->caret_byte = self->paras[self->caret_para].byte_len;
      }
      if (!shift) {
        self->anchor_para = self->caret_para;
        self->anchor_byte = self->caret_byte;
      }
      notify_caret_and_format(self);
      return TRUE;
    default:
      break;
  }

  return FALSE;
}

static void on_key_released(GtkEventControllerKey *ctrl, guint keyval, guint keycode,
                            GdkModifierType state, gpointer user_data) {
  (void)keyval;
  (void)keycode;
  (void)state;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  GdkEvent *ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(ctrl));
  if (ev) gtk_im_context_filter_keypress(self->im_ctx, ev);
}

static void on_focus_enter(GtkEventControllerFocus *ctrl, gpointer user_data) {
  (void)ctrl;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  gtk_im_context_focus_in(self->im_ctx);
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void on_focus_leave(GtkEventControllerFocus *ctrl, gpointer user_data) {
  (void)ctrl;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  gtk_im_context_focus_out(self->im_ctx);
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void on_click_pressed(GtkGestureClick *gesture, int n_press, double x, double y,
                             gpointer user_data) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(user_data);
  gtk_widget_grab_focus(GTK_WIDGET(self));

  uint64_t np = 0, nb = 0;
  hit_test_px(self, x, y, &np, &nb);
  GdkModifierType mods = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(gesture));
  bool shift = (mods & GDK_SHIFT_MASK) != 0;

  if (n_press == 2 && self->n_paras > 0 && np < self->n_paras) {
    /* Double-click selects word */
    const char *txt = self->paras[np].text;
    size_t len = self->paras[np].byte_len;
    size_t s = (size_t)nb, e = (size_t)nb;
    while (s > 0 && txt[s - 1] != ' ' && txt[s - 1] != '\t') s--;
    while (e < len && txt[e] != ' ' && txt[e] != '\t') e++;
    self->anchor_para = np;
    self->anchor_byte = s;
    self->caret_para = np;
    self->caret_byte = e;
  } else {
    self->caret_para = np;
    self->caret_byte = nb;
    if (!shift) {
      self->anchor_para = np;
      self->anchor_byte = nb;
    }
  }
  self->pending_fmt_mask = 0;
  notify_caret_and_format(self);
}

/* ---------------- GtkWidget layout & snapshot ---------------- */

static void night_word_canvas_measure(GtkWidget *widget, GtkOrientation orientation, int for_size,
                                      int *minimum, int *natural, int *min_base, int *nat_base) {
  (void)for_size;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(widget);
  double s = mpt_to_px_scale(self);
  if (orientation == GTK_ORIENTATION_HORIZONTAL) {
    int nat_w = (int)ceil((self->has_dl ? self->dl.page_w : 612000) * s + 48.0);
    *minimum = 320;
    *natural = MAX(nat_w, 320);
  } else {
    int32_t single_h = (self->has_dl ? self->dl.page_h : 792000);
    uint64_t pages = (self->has_dl && self->dl.pages > 0) ? self->dl.pages : 1;
    int64_t content_h = (int64_t)pages * single_h;
    if (self->has_dl && self->dl.n_lines > 0) {
      const NlLayoutLine *last = &self->dl.lines[self->dl.n_lines - 1];
      int64_t needed = (int64_t)last->y + last->h + self->dl.page_margin;
      if (needed > content_h) content_h = needed;
    }
    int nat_h = (int)ceil((double)content_h * s + 48.0);
    *minimum = 240;
    *natural = MAX(nat_h, 240);
  }
  *min_base = -1;
  *nat_base = -1;
}

static void night_word_canvas_size_allocate(GtkWidget *widget, int width, int height, int baseline) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(widget);
  GTK_WIDGET_CLASS(night_word_canvas_parent_class)->size_allocate(widget, width, height, baseline);

  /* Measure hidden CSS probe children so gtk_widget_get_color resolves theme named colors cleanly */
  GtkWidget *probes[] = {self->probe_paper_bg, self->probe_paper_fg, self->probe_accent, self->probe_border};
  GtkAllocation zero_alloc = {0, 0, 1, 1};
  for (size_t i = 0; i < G_N_ELEMENTS(probes); i++) {
    if (probes[i]) gtk_widget_size_allocate(probes[i], &zero_alloc, -1);
  }

  uint32_t w_mpt = current_layout_width_mpt(self);
  if (self->bridge && self->doc != 0 && w_mpt != self->last_layout_width_mpt) {
    NlDisplayList next_dl = {0};
    GError *err = NULL;
    if (nl_bridge_doc_layout(self->bridge, self->doc, w_mpt, &next_dl, &err)) {
      nl_display_list_free(&self->dl);
      self->dl = next_dl;
      self->has_dl = true;
      self->last_layout_width_mpt = w_mpt;
    } else {
      g_clear_error(&err);
    }
  }
}

static void night_word_canvas_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(widget);

  GdkRGBA paper_bg = {0};
  GdkRGBA paper_fg = {0};
  GdkRGBA accent = {0};
  GdkRGBA border_col = {0};
  gtk_widget_get_color(self->probe_paper_bg, &paper_bg);
  gtk_widget_get_color(self->probe_paper_fg, &paper_fg);
  gtk_widget_get_color(self->probe_accent, &accent);
  gtk_widget_get_color(self->probe_border, &border_col);

  double s = mpt_to_px_scale(self);
  double ox = 0, oy = 0;
  page_origin_px(self, &ox, &oy);

  int32_t page_w_mpt = self->has_dl ? self->dl.page_w : 612000;
  int32_t single_page_h_mpt = self->has_dl ? self->dl.page_h : 792000;
  uint64_t pages = (self->has_dl && self->dl.pages > 0) ? self->dl.pages : 1;
  int64_t page_h_mpt = (int64_t)pages * single_page_h_mpt;
  if (self->has_dl && self->dl.n_lines > 0) {
    const NlLayoutLine *last = &self->dl.lines[self->dl.n_lines - 1];
    int64_t needed = (int64_t)last->y + last->h + self->dl.page_margin;
    if (needed > page_h_mpt) page_h_mpt = needed;
  }

  graphene_rect_t page_rect = GRAPHENE_RECT_INIT((float)ox, (float)oy,
                                                 (float)(page_w_mpt * s),
                                                 (float)((double)page_h_mpt * s));

  /* Page sheet border + background (all resolved from Libadwaita theme tokens) */
  graphene_rect_t border_rect = GRAPHENE_RECT_INIT(page_rect.origin.x - 1.0f, page_rect.origin.y - 1.0f,
                                                   page_rect.size.width + 2.0f, page_rect.size.height + 2.0f);
  gtk_snapshot_append_color(snapshot, &border_col, &border_rect);
  gtk_snapshot_append_color(snapshot, &paper_bg, &page_rect);
  for (uint64_t pg = 1; pg < pages; pg++) {
    float py = (float)(oy + (double)(pg * (uint64_t)single_page_h_mpt) * s);
    graphene_rect_t sep = GRAPHENE_RECT_INIT((float)ox, py, (float)(page_w_mpt * s), 1.0f);
    gtk_snapshot_append_color(snapshot, &border_col, &sep);
  }

  /* Selection highlight pass */
  if (self->has_dl && has_selection(self)) {
    uint64_t p0, b0, p1, b1;
    get_ordered_selection(self, &p0, &b0, &p1, &b1);
    GdkRGBA sel_bg = accent;
    sel_bg.alpha = 0.28f;

    for (size_t li = 0; li < self->dl.n_lines; li++) {
      const NlLayoutLine *line = &self->dl.lines[li];
      if (line->para < p0 || line->para > p1) continue;
      uint64_t ls = (line->para == p0) ? b0 : 0;
      uint64_t le = (line->para == p1) ? b1 : UINT64_MAX;
      for (size_t ri = 0; ri < line->n_runs; ri++) {
        const NlLayoutRun *r = &line->runs[ri];
        uint64_t rs = r->byte_start;
        uint64_t re = r->byte_start + r->text_len;
        if (re <= ls || rs >= le) continue;
        uint64_t hs = MAX(rs, ls);
        uint64_t he = MIN(re, le);
        int32_t x0m = run_x_at_byte(r, hs);
        int32_t x1m = run_x_at_byte(r, he);
        if (x1m > x0m) {
          graphene_rect_t srect = GRAPHENE_RECT_INIT((float)(ox + x0m * s),
                                                     (float)(oy + line->y * s),
                                                     (float)((x1m - x0m) * s),
                                                     (float)(line->h * s));
          gtk_snapshot_append_color(snapshot, &sel_bg, &srect);
        }
      }
    }
  }

  /* Text runs pass via Pango */
  if (self->has_dl) {
    PangoContext *pctx = gtk_widget_get_pango_context(widget);
    for (size_t li = 0; li < self->dl.n_lines; li++) {
      const NlLayoutLine *line = &self->dl.lines[li];
      for (size_t ri = 0; ri < line->n_runs; ri++) {
        const NlLayoutRun *r = &line->runs[ri];
        if (!r->text || r->text_len == 0) continue;
        /* Tabs and pure U+000B soft-break characters occupy advance width without visible glyphs */
        if (r->text_len == 1 && (r->text[0] == '\t' || r->text[0] == '\x0b')) continue;

        const char *draw_txt = r->text;
        size_t draw_len = r->text_len;
        GString *clean_buf = NULL;
        if (memchr(r->text, '\x0b', r->text_len) != NULL || memchr(r->text, '\t', r->text_len) != NULL) {
          clean_buf = g_string_sized_new((gsize)r->text_len);
          for (size_t k = 0; k < r->text_len; k++) {
            if (r->text[k] != '\x0b' && r->text[k] != '\t') {
              g_string_append_c(clean_buf, r->text[k]);
            }
          }
          if (clean_buf->len == 0) {
            g_string_free(clean_buf, TRUE);
            continue;
          }
          draw_txt = clean_buf->str;
          draw_len = clean_buf->len;
        }

        PangoLayout *layout = pango_layout_new(pctx);
        PangoFontDescription *desc = pango_font_description_new();
        pango_font_description_set_family(desc, (r->font && *r->font) ? r->font : "Carlito");
        pango_font_description_set_absolute_size(desc,
            ((double)r->size / 1000.0) * (96.0 / 72.0) * self->zoom * PANGO_SCALE);
        pango_font_description_set_weight(desc, r->bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
        pango_font_description_set_style(desc, r->italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
        pango_layout_set_font_description(layout, desc);
        pango_font_description_free(desc);

        /* Disable kerning and ligatures so Pango matches core milli-point advance widths */
        PangoAttrList *attrs = pango_attr_list_new();
        pango_attr_list_insert(attrs, pango_attr_font_features_new("kern 0, liga 0, clig 0"));
        if (r->underline) {
          pango_attr_list_insert(attrs, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
        }
        pango_layout_set_attributes(layout, attrs);
        pango_attr_list_unref(attrs);

        pango_layout_set_text(layout, draw_txt, (int)draw_len);
        if (clean_buf) g_string_free(clean_buf, TRUE);
        double layout_baseline_px = (double)pango_layout_get_baseline(layout) / (double)PANGO_SCALE;
        double rx = ox + (double)r->x * s;
        double ry = oy + (double)line->baseline * s - layout_baseline_px;

        gtk_snapshot_save(snapshot);
        gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT((float)rx, (float)ry));
        gtk_snapshot_append_layout(snapshot, layout, &paper_fg);
        gtk_snapshot_restore(snapshot);

        g_object_unref(layout);
      }
    }
  }

  /* Caret + optional IME preedit overlay */
  if (gtk_widget_has_focus(widget)) {
    int32_t cxm = 0, cym = 0, chm = 16500;
    find_caret_geometry_mpt(self, self->caret_para, self->caret_byte, &cxm, &cym, &chm);
    float cx = (float)(ox + cxm * s);
    float cy = (float)(oy + cym * s);
    float ch = (float)(chm * s);

    if (self->preedit_str && *self->preedit_str) {
      PangoContext *pctx = gtk_widget_get_pango_context(widget);
      PangoLayout *playout = pango_layout_new(pctx);
      PangoFontDescription *desc = pango_font_description_new();
      pango_font_description_set_family(desc, "Carlito");
      pango_font_description_set_absolute_size(desc, 11.0 * (96.0 / 72.0) * self->zoom * PANGO_SCALE);
      pango_layout_set_font_description(playout, desc);
      pango_font_description_free(desc);

      PangoAttrList *attrs = pango_attr_list_new();
      pango_attr_list_insert(attrs, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
      pango_layout_set_attributes(playout, attrs);
      pango_attr_list_unref(attrs);
      pango_layout_set_text(playout, self->preedit_str, -1);

      int pw = 0, ph = 0;
      pango_layout_get_pixel_size(playout, &pw, &ph);
      graphene_rect_t pre_bg = GRAPHENE_RECT_INIT(cx, cy, (float)pw + 2.0f, ch);
      gtk_snapshot_append_color(snapshot, &paper_bg, &pre_bg);

      gtk_snapshot_save(snapshot);
      gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(cx, cy));
      gtk_snapshot_append_layout(snapshot, playout, &accent);
      gtk_snapshot_restore(snapshot);
      cx += (float)pw;
      g_object_unref(playout);
    }

    graphene_rect_t caret_rect = GRAPHENE_RECT_INIT(cx, cy, 2.0f, ch);
    gtk_snapshot_append_color(snapshot, &accent, &caret_rect);
  }
}

/* ---------------- GtkAccessibleText implementation ---------------- */

static char *collect_full_document_utf8(NightWordCanvas *self, size_t *out_len) {
  GString *gs = g_string_new("");
  for (size_t i = 0; i < self->n_paras; i++) {
    if (i > 0) g_string_append_c(gs, '\n');
    g_string_append_len(gs, self->paras[i].text, (gssize)self->paras[i].byte_len);
  }
  if (out_len) *out_len = gs->len;
  return g_string_free(gs, FALSE);
}

static GBytes *a11y_get_contents(GtkAccessibleText *text, unsigned int start, unsigned int end) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  size_t full_len = 0;
  char *full = collect_full_document_utf8(self, &full_len);
  glong total_chars = g_utf8_strlen(full, (gssize)full_len);
  unsigned int s = MIN(start, (unsigned int)total_chars);
  unsigned int e = MIN(end, (unsigned int)total_chars);
  if (e <= s) {
    g_free(full);
    return g_bytes_new_static("", 0);
  }
  const char *p0 = g_utf8_offset_to_pointer(full, (glong)s);
  const char *p1 = g_utf8_offset_to_pointer(full, (glong)e);
  GBytes *res = g_bytes_new(p0, (gsize)(p1 - p0));
  g_free(full);
  return res;
}

static GBytes *a11y_get_contents_at(GtkAccessibleText *text, unsigned int offset,
                                    GtkAccessibleTextGranularity granularity,
                                    unsigned int *start, unsigned int *end) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  size_t full_len = 0;
  char *full = collect_full_document_utf8(self, &full_len);
  unsigned int total_chars = (unsigned int)g_utf8_strlen(full, (gssize)full_len);
  unsigned int off = MIN(offset, total_chars);
  unsigned int s = off, e = off;

  if (total_chars == 0) {
    *start = 0;
    *end = 0;
    g_free(full);
    return g_bytes_new_static("", 0);
  }

  switch (granularity) {
    case GTK_ACCESSIBLE_TEXT_GRANULARITY_CHARACTER:
      s = off;
      e = MIN(off + 1, total_chars);
      break;
    case GTK_ACCESSIBLE_TEXT_GRANULARITY_WORD: {
      const char *cur = g_utf8_offset_to_pointer(full, (glong)off);
      const char *ws = cur;
      while (ws > full) {
        const char *prev = g_utf8_find_prev_char(full, ws);
        gunichar ch = g_utf8_get_char(prev);
        if (g_unichar_isspace(ch)) break;
        ws = prev;
      }
      const char *we = cur;
      while (*we) {
        gunichar ch = g_utf8_get_char(we);
        if (g_unichar_isspace(ch)) break;
        we = g_utf8_next_char(we);
      }
      s = (unsigned int)g_utf8_pointer_to_offset(full, ws);
      e = (unsigned int)g_utf8_pointer_to_offset(full, we);
      break;
    }
    case GTK_ACCESSIBLE_TEXT_GRANULARITY_SENTENCE:
    case GTK_ACCESSIBLE_TEXT_GRANULARITY_PARAGRAPH:
    case GTK_ACCESSIBLE_TEXT_GRANULARITY_LINE:
    default: {
      uint64_t p = 0, b = 0;
      doc_char_to_para_byte(self, off, &p, &b);
      s = (unsigned int)para_byte_to_doc_char(self, p, 0);
      e = (p < self->n_paras)
              ? (unsigned int)(s + self->paras[p].char_len)
              : total_chars;
      break;
    }
  }

  *start = s;
  *end = e;
  g_free(full);
  return a11y_get_contents(text, s, e);
}

static unsigned int a11y_get_caret_position(GtkAccessibleText *text) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  return (unsigned int)para_byte_to_doc_char(self, self->caret_para, self->caret_byte);
}

static gboolean a11y_get_selection(GtkAccessibleText *text, gsize *n_ranges,
                                   GtkAccessibleTextRange **ranges) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  if (!has_selection(self)) {
    *n_ranges = 0;
    if (ranges) *ranges = NULL;
    return FALSE;
  }
  uint64_t p0, b0, p1, b1;
  get_ordered_selection(self, &p0, &b0, &p1, &b1);
  uint64_t c0 = para_byte_to_doc_char(self, p0, b0);
  uint64_t c1 = para_byte_to_doc_char(self, p1, b1);
  *n_ranges = 1;
  if (ranges) {
    *ranges = g_new(GtkAccessibleTextRange, 1);
    (*ranges)[0].start = (gsize)c0;
    (*ranges)[0].length = (gsize)(c1 - c0);
  }
  return TRUE;
}

static void a11y_get_default_attributes(GtkAccessibleText *text,
                                        char ***attribute_names,
                                        char ***attribute_values) {
  (void)text;
  if (attribute_names) {
    char **names = g_new(char *, 3);
    names[0] = g_strdup(GTK_ACCESSIBLE_ATTRIBUTE_FAMILY);
    names[1] = g_strdup(GTK_ACCESSIBLE_ATTRIBUTE_SIZE);
    names[2] = NULL;
    *attribute_names = names;
  }
  if (attribute_values) {
    char **vals = g_new(char *, 3);
    vals[0] = g_strdup("Carlito");
    vals[1] = g_strdup("11");
    vals[2] = NULL;
    *attribute_values = vals;
  }
}

static gboolean a11y_get_attributes(GtkAccessibleText *text, unsigned int offset,
                                    gsize *n_ranges, GtkAccessibleTextRange **ranges,
                                    char ***attribute_names, char ***attribute_values) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  uint64_t p = 0, b = 0;
  doc_char_to_para_byte(self, offset, &p, &b);

  bool bold = false, italic = false, underline = false;
  uint64_t rs_char = offset, rlen_char = 1;
  if (self->has_dl) {
    for (size_t li = 0; li < self->dl.n_lines; li++) {
      const NlLayoutLine *line = &self->dl.lines[li];
      if (line->para != p) continue;
      for (size_t ri = 0; ri < line->n_runs; ri++) {
        const NlLayoutRun *r = &line->runs[ri];
        if (b >= r->byte_start && b <= r->byte_start + r->text_len) {
          bold = r->bold;
          italic = r->italic;
          underline = r->underline;
          rs_char = para_byte_to_doc_char(self, p, r->byte_start);
          rlen_char = r->text ? (uint64_t)g_utf8_strlen(r->text, (gssize)r->text_len) : 0;
          break;
        }
      }
    }
  }

  *n_ranges = 1;
  if (ranges) {
    *ranges = g_new(GtkAccessibleTextRange, 1);
    (*ranges)[0].start = (gsize)rs_char;
    (*ranges)[0].length = (gsize)(rlen_char > 0 ? rlen_char : 1);
  }
  if (attribute_names) {
    char **names = g_new(char *, 4);
    names[0] = g_strdup(GTK_ACCESSIBLE_ATTRIBUTE_WEIGHT);
    names[1] = g_strdup(GTK_ACCESSIBLE_ATTRIBUTE_STYLE);
    names[2] = g_strdup(GTK_ACCESSIBLE_ATTRIBUTE_UNDERLINE);
    names[3] = NULL;
    *attribute_names = names;
  }
  if (attribute_values) {
    char **vals = g_new(char *, 4);
    vals[0] = g_strdup(bold ? "700" : "400");
    vals[1] = g_strdup(italic ? GTK_ACCESSIBLE_ATTRIBUTE_STYLE_ITALIC
                              : GTK_ACCESSIBLE_ATTRIBUTE_STYLE_NORMAL);
    vals[2] = g_strdup(underline ? GTK_ACCESSIBLE_ATTRIBUTE_UNDERLINE_SINGLE
                                 : GTK_ACCESSIBLE_ATTRIBUTE_UNDERLINE_NONE);
    vals[3] = NULL;
    *attribute_values = vals;
  }
  return TRUE;
}

#if GTK_CHECK_VERSION(4, 16, 0)
static gboolean a11y_get_extents(GtkAccessibleText *text, unsigned int start, unsigned int end,
                                 graphene_rect_t *extents) {
  (void)end;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  uint64_t p = 0, b = 0;
  doc_char_to_para_byte(self, start, &p, &b);
  int32_t xm = 0, ym = 0, hm = 16500;
  find_caret_geometry_mpt(self, p, b, &xm, &ym, &hm);
  double ox = 0, oy = 0;
  page_origin_px(self, &ox, &oy);
  double s = mpt_to_px_scale(self);
  *extents = GRAPHENE_RECT_INIT((float)(ox + xm * s), (float)(oy + ym * s), 4.0f, (float)(hm * s));
  return TRUE;
}

static gboolean a11y_get_offset(GtkAccessibleText *text, const graphene_point_t *point,
                                unsigned int *offset) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  uint64_t p = 0, b = 0;
  hit_test_px(self, point->x, point->y, &p, &b);
  *offset = (unsigned int)para_byte_to_doc_char(self, p, b);
  return TRUE;
}
#endif

#if GTK_CHECK_VERSION(4, 22, 0)
static gboolean a11y_set_caret_position(GtkAccessibleText *text, unsigned int offset) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  uint64_t p = 0, b = 0;
  doc_char_to_para_byte(self, offset, &p, &b);
  self->caret_para = p;
  self->caret_byte = b;
  self->anchor_para = p;
  self->anchor_byte = b;
  notify_caret_and_format(self);
  return TRUE;
}

static gboolean a11y_set_selection(GtkAccessibleText *text, gsize i, GtkAccessibleTextRange *range) {
  if (i != 0 || !range) return FALSE;
  NightWordCanvas *self = NIGHT_WORD_CANVAS(text);
  uint64_t p0 = 0, b0 = 0, p1 = 0, b1 = 0;
  doc_char_to_para_byte(self, (uint64_t)range->start, &p0, &b0);
  doc_char_to_para_byte(self, (uint64_t)(range->start + range->length), &p1, &b1);
  night_word_canvas_select_range(self, p0, b0, p1, b1);
  return TRUE;
}
#endif

static void night_word_canvas_accessible_text_init(GtkAccessibleTextInterface *iface) {
  iface->get_contents = a11y_get_contents;
  iface->get_contents_at = a11y_get_contents_at;
  iface->get_caret_position = a11y_get_caret_position;
  iface->get_selection = a11y_get_selection;
  iface->get_attributes = a11y_get_attributes;
  iface->get_default_attributes = a11y_get_default_attributes;
#if GTK_CHECK_VERSION(4, 16, 0)
  iface->get_extents = a11y_get_extents;
  iface->get_offset = a11y_get_offset;
#endif
#if GTK_CHECK_VERSION(4, 22, 0)
  iface->set_caret_position = a11y_set_caret_position;
  iface->set_selection = a11y_set_selection;
#endif
}

/* ---------------- GObject lifecycle ---------------- */

static GtkWidget *make_color_probe(GtkWidget *parent, const char *css_class) {
  GtkWidget *w = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_set_can_target(w, FALSE);
  gtk_widget_set_focusable(w, FALSE);
  gtk_widget_add_css_class(w, css_class);
  gtk_widget_set_parent(w, parent);
  return w;
}

static void night_word_canvas_init(NightWordCanvas *self) {
  self->zoom = 1.0;
  gtk_widget_set_focusable(GTK_WIDGET(self), TRUE);
  gtk_widget_set_can_focus(GTK_WIDGET(self), TRUE);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(self), TRUE);

  gtk_accessible_update_property(GTK_ACCESSIBLE(self),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, "NightWord document canvas",
                                 -1);

  self->probe_paper_bg = make_color_probe(GTK_WIDGET(self), "nl-probe-paper-bg");
  self->probe_paper_fg = make_color_probe(GTK_WIDGET(self), "nl-probe-paper-fg");
  self->probe_accent = make_color_probe(GTK_WIDGET(self), "nl-probe-accent");
  self->probe_border = make_color_probe(GTK_WIDGET(self), "nl-probe-border");

  self->im_ctx = gtk_im_multicontext_new();
  gtk_im_context_set_client_widget(self->im_ctx, GTK_WIDGET(self));
  g_signal_connect(self->im_ctx, "commit", G_CALLBACK(on_im_commit), self);
  g_signal_connect(self->im_ctx, "preedit-changed", G_CALLBACK(on_im_preedit_changed), self);
  g_signal_connect(self->im_ctx, "preedit-end", G_CALLBACK(on_im_preedit_end), self);

  GtkEventController *key_ctrl = gtk_event_controller_key_new();
  gtk_event_controller_key_set_im_context(GTK_EVENT_CONTROLLER_KEY(key_ctrl), self->im_ctx);
  g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_key_pressed), self);
  g_signal_connect(key_ctrl, "key-released", G_CALLBACK(on_key_released), self);
  gtk_widget_add_controller(GTK_WIDGET(self), key_ctrl);

  GtkEventController *focus_ctrl = gtk_event_controller_focus_new();
  g_signal_connect(focus_ctrl, "enter", G_CALLBACK(on_focus_enter), self);
  g_signal_connect(focus_ctrl, "leave", G_CALLBACK(on_focus_leave), self);
  gtk_widget_add_controller(GTK_WIDGET(self), focus_ctrl);

  GtkGesture *click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
  g_signal_connect(click, "pressed", G_CALLBACK(on_click_pressed), self);
  gtk_widget_add_controller(GTK_WIDGET(self), GTK_EVENT_CONTROLLER(click));
}

static void night_word_canvas_dispose(GObject *obj) {
  NightWordCanvas *self = NIGHT_WORD_CANVAS(obj);
  g_clear_pointer(&self->probe_paper_bg, gtk_widget_unparent);
  g_clear_pointer(&self->probe_paper_fg, gtk_widget_unparent);
  g_clear_pointer(&self->probe_accent, gtk_widget_unparent);
  g_clear_pointer(&self->probe_border, gtk_widget_unparent);
  if (self->im_ctx) {
    gtk_im_context_set_client_widget(self->im_ctx, NULL);
    g_clear_object(&self->im_ctx);
  }
  g_clear_pointer(&self->preedit_str, g_free);
  nl_display_list_free(&self->dl);
  clear_cached_paras(self);
  G_OBJECT_CLASS(night_word_canvas_parent_class)->dispose(obj);
}

static void night_word_canvas_class_init(NightWordCanvasClass *klass) {
  GObjectClass *obj_class = G_OBJECT_CLASS(klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);

  obj_class->dispose = night_word_canvas_dispose;
  widget_class->measure = night_word_canvas_measure;
  widget_class->size_allocate = night_word_canvas_size_allocate;
  widget_class->snapshot = night_word_canvas_snapshot;

  gtk_widget_class_set_css_name(widget_class, "nightword-canvas");
  gtk_widget_class_set_accessible_role(widget_class, GTK_ACCESSIBLE_ROLE_TEXT_BOX);

  signals[SIGNAL_DOCUMENT_CHANGED] = g_signal_new(
      "document-changed", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL,
      G_TYPE_NONE, 0);
  signals[SIGNAL_FORMAT_STATE_CHANGED] = g_signal_new(
      "format-state-changed", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL,
      G_TYPE_NONE, 0);
  signals[SIGNAL_BRIDGE_ERROR] = g_signal_new(
      "bridge-error", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL,
      G_TYPE_NONE, 1, G_TYPE_STRING);
}

GtkWidget *night_word_canvas_new(NlBridge *bridge) {
  NightWordCanvas *self = g_object_new(NIGHT_WORD_TYPE_CANVAS, NULL);
  self->bridge = bridge;
  return GTK_WIDGET(self);
}
