#ifndef NL_WINDOW_H
#define NL_WINDOW_H

#include <adwaita.h>
#include "nl_bridge.h"

G_BEGIN_DECLS

#define NIGHT_WORD_TYPE_WINDOW (night_word_window_get_type())
G_DECLARE_FINAL_TYPE(NightWordWindow, night_word_window, NIGHT_WORD, WINDOW, AdwApplicationWindow)

GtkWidget *night_word_window_new(AdwApplication *app, NlBridge *bridge);

bool night_word_window_open_path(NightWordWindow *self, const char *path, GError **error);
void night_word_window_request_open_path(NightWordWindow *self, const char *path);
void night_word_window_request_new(NightWordWindow *self);
bool night_word_window_save_to_path(NightWordWindow *self, const char *path, GError **error);
void night_word_window_new_document(NightWordWindow *self);

void night_word_window_show_error(NightWordWindow *self, const char *title, const char *detail);
bool night_word_window_has_pending_prompt(NightWordWindow *self);
GtkWidget *night_word_window_get_canvas(NightWordWindow *self);
uint64_t night_word_window_get_doc(NightWordWindow *self);
bool night_word_window_is_dirty(NightWordWindow *self);
const char *night_word_window_get_banner_title(NightWordWindow *self);

#ifdef NIGHTLIFE_ENABLE_TEST_HOOKS
bool night_word_window_test_insert_and_save(NightWordWindow *self,
                                            const char *insert_text,
                                            bool apply_bold,
                                            const char *save_path,
                                            GError **error);
#endif

G_END_DECLS

#endif /* NL_WINDOW_H */
