#ifndef NL_WINDOW_H
#define NL_WINDOW_H

#include <adwaita.h>
#include "nl_bridge.h"

G_BEGIN_DECLS

#define NIGHT_WORD_TYPE_WINDOW (night_word_window_get_type())
G_DECLARE_FINAL_TYPE(NightWordWindow, night_word_window, NIGHT_WORD, WINDOW, AdwApplicationWindow)

GtkWidget *night_word_window_new(AdwApplication *app, NlBridge *bridge);

bool night_word_window_open_path(NightWordWindow *self, const char *path, GError **error);
bool night_word_window_save_to_path(NightWordWindow *self, const char *path, GError **error);
void night_word_window_new_document(NightWordWindow *self);

/* Test / automation hooks driving the live canvas widget */
bool night_word_window_test_insert_and_save(NightWordWindow *self,
                                            const char *insert_text,
                                            bool apply_bold,
                                            const char *save_path,
                                            GError **error);

G_END_DECLS

#endif /* NL_WINDOW_H */
