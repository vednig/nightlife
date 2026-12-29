#ifndef NL_CANVAS_H
#define NL_CANVAS_H

#include <gtk/gtk.h>
#include "nl_bridge.h"

G_BEGIN_DECLS

#define NIGHT_WORD_TYPE_CANVAS (night_word_canvas_get_type())
G_DECLARE_FINAL_TYPE(NightWordCanvas, night_word_canvas, NIGHT_WORD, CANVAS, GtkWidget)

void nl_register_carlito_font(const char *argv0);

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

void night_word_canvas_select_all(NightWordCanvas *self);
void night_word_canvas_select_range(NightWordCanvas *self,
                                    uint64_t start_para, uint64_t start_byte,
                                    uint64_t end_para, uint64_t end_byte);
void night_word_canvas_get_caret(NightWordCanvas *self, uint64_t *out_para, uint64_t *out_byte);
void night_word_canvas_get_active_format(NightWordCanvas *self, bool *out_b, bool *out_i, bool *out_u);
const NlDisplayList *night_word_canvas_get_display_list(NightWordCanvas *self);

G_END_DECLS

#endif /* NL_CANVAS_H */
