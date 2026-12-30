#ifndef NL_CANVAS_H
#define NL_CANVAS_H

#include <gtk/gtk.h>
#include "nl_bridge.h"

G_BEGIN_DECLS

#define NIGHT_WORD_TYPE_CANVAS (night_word_canvas_get_type())
G_DECLARE_FINAL_TYPE(NightWordCanvas, night_word_canvas, NIGHT_WORD, CANVAS, GtkWidget)

/* Registers bundled Carlito OFL TTFs relative to executable or install datadir; fails loudly if missing. */
bool nl_register_carlito_font(GError **error);

GtkWidget *night_word_canvas_new(NlBridge *bridge);

void night_word_canvas_set_document(NightWordCanvas *self, uint64_t doc);
uint64_t night_word_canvas_get_document(NightWordCanvas *self);

void night_word_canvas_refresh(NightWordCanvas *self);
void night_word_canvas_set_zoom(NightWordCanvas *self, double zoom);
double night_word_canvas_get_zoom(NightWordCanvas *self);

/* Editing actions (all mutations go through Bridge transactions). */
bool night_word_canvas_insert_text_at_caret(NightWordCanvas *self, const char *utf8, GError **error);
bool night_word_canvas_backspace(NightWordCanvas *self, GError **error);
bool night_word_canvas_delete_forward(NightWordCanvas *self, GError **error);
bool night_word_canvas_toggle_format(NightWordCanvas *self, uint32_t fmt_bit, GError **error);
bool night_word_canvas_undo(NightWordCanvas *self, GError **error);
bool night_word_canvas_redo(NightWordCanvas *self, GError **error);

/* Plain-text clipboard helpers */
char *night_word_canvas_get_selected_text(NightWordCanvas *self);
bool night_word_canvas_cut(NightWordCanvas *self, GdkClipboard *clipboard, GError **error);
bool night_word_canvas_copy(NightWordCanvas *self, GdkClipboard *clipboard);
void night_word_canvas_paste(NightWordCanvas *self, GdkClipboard *clipboard);

void night_word_canvas_select_all(NightWordCanvas *self);
void night_word_canvas_select_range(NightWordCanvas *self,
                                    uint64_t start_para, uint64_t start_byte,
                                    uint64_t end_para, uint64_t end_byte);
void night_word_canvas_move_to_document_end(NightWordCanvas *self, bool extend);
void night_word_canvas_move_word(NightWordCanvas *self, int dir, bool extend);
void night_word_canvas_scroll_to_caret(NightWordCanvas *self);
void night_word_canvas_get_caret_rect_px(NightWordCanvas *self, graphene_rect_t *out_rect);

void night_word_canvas_get_caret(NightWordCanvas *self, uint64_t *out_para, uint64_t *out_byte);
void night_word_canvas_get_caret_line_col(NightWordCanvas *self, uint64_t *out_line, uint64_t *out_col);
void night_word_canvas_get_active_format(NightWordCanvas *self, bool *out_b, bool *out_i, bool *out_u);
const NlDisplayList *night_word_canvas_get_display_list(NightWordCanvas *self);
double night_word_canvas_get_mpt_to_px(NightWordCanvas *self);
uint64_t night_word_canvas_get_layout_range_calls(NightWordCanvas *self);

/* Programmatic key helper for testing navigation / drag / editing */
void night_word_canvas_drag_select_points(NightWordCanvas *self, double x0, double y0, double x1, double y1);
void night_word_canvas_press_backspace(NightWordCanvas *self);

G_END_DECLS

#endif /* NL_CANVAS_H */
