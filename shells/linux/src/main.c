#include <adwaita.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nl_bridge.h"
#include "nl_canvas.h"
#include "nl_window.h"

typedef struct {
  NlBridge bridge;
  char *open_path;
  char *test_insert;
  bool test_bold;
  char *test_save_to;
  bool smoke_test;
  int exit_code;
} AppState;

extern void nightword_register_resource(void);

/* PL-007: Load icons and CSS exclusively from compiled GResource */
static void register_gresource_assets(void) {
  static gsize reg_once = 0;
  if (g_once_init_enter(&reg_once)) {
    nightword_register_resource();
    g_once_init_leave(&reg_once, 1);
  }
  GdkDisplay *display = gdk_display_get_default();
  if (!display) return;

  GtkIconTheme *theme = gtk_icon_theme_get_for_display(display);
  gtk_icon_theme_add_resource_path(theme, "/io/nightlife/NightWord/icons");

  GtkCssProvider *provider = gtk_css_provider_new();
  gtk_css_provider_load_from_resource(provider, "/io/nightlife/NightWord/style.css");
  gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(provider),
                                             GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);
}

static gboolean on_smoke_quit_timeout(gpointer user_data) {
  g_application_quit(G_APPLICATION(user_data));
  return G_SOURCE_REMOVE;
}

static void on_activate(GApplication *app, gpointer user_data) {
  AppState *st = (AppState *)user_data;

  adw_style_manager_set_color_scheme(adw_style_manager_get_default(), ADW_COLOR_SCHEME_DEFAULT);
  register_gresource_assets();

  GtkWindow *existing = gtk_application_get_active_window(GTK_APPLICATION(app));
  GtkWidget *win = existing ? GTK_WIDGET(existing)
                            : night_word_window_new(ADW_APPLICATION(app), &st->bridge);
  gtk_window_set_icon_name(GTK_WINDOW(win), "io.nightlife.NightWord");
  gtk_window_present(GTK_WINDOW(win));

  bool open_ok = true;
  if (st->open_path) {
    char *path = g_steal_pointer(&st->open_path);
    if (existing && night_word_window_is_dirty(NIGHT_WORD_WINDOW(win))) {
      /* PL-001: Respect unsaved edits on an active window when opening a file */
      night_word_window_request_open_path(NIGHT_WORD_WINDOW(win), path);
    } else {
      GError *err = NULL;
      if (!night_word_window_open_path(NIGHT_WORD_WINDOW(win), path, &err)) {
        const char *msg = err ? err->message : "unknown error";
        g_printerr("Failed to open %s: %s\n", path, msg);
        /* PL-006: Present visible error dialog on CLI open failure */
        night_word_window_show_error(NIGHT_WORD_WINDOW(win), "Open Failed", msg);
        g_clear_error(&err);
        st->exit_code = 1;
        open_ok = false;
      }
    }
    g_free(path);
  }

#ifdef NIGHTLIFE_ENABLE_TEST_HOOKS
  if (st->test_insert || st->test_save_to) {
    if (open_ok) {
      GError *err = NULL;
      if (!night_word_window_test_insert_and_save(NIGHT_WORD_WINDOW(win),
                                                  st->test_insert,
                                                  st->test_bold,
                                                  st->test_save_to,
                                                  &err)) {
        g_printerr("Test hook failed: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        st->exit_code = 1;
      }
    }
    g_timeout_add(150, on_smoke_quit_timeout, app);
    return;
  }
#else
  (void)open_ok;
#endif

  if (st->smoke_test) {
    g_timeout_add(300, on_smoke_quit_timeout, app);
  }
}

static int on_command_line(GApplication *app, GApplicationCommandLine *cmdline, gpointer user_data) {
  AppState *st = (AppState *)user_data;
  int argc = 0;
  char **argv = g_application_command_line_get_arguments(cmdline, &argc);

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--smoke-test") == 0) {
      st->smoke_test = true;
    } else if (strncmp(argv[i], "--test-", 7) == 0) {
#ifdef NIGHTLIFE_ENABLE_TEST_HOOKS
      if (strcmp(argv[i], "--test-bold") == 0) {
        st->test_bold = true;
      } else if (strcmp(argv[i], "--test-insert") == 0 && i + 1 < argc) {
        g_free(st->test_insert);
        st->test_insert = g_strdup(argv[++i]);
      } else if (strcmp(argv[i], "--test-save-to") == 0 && i + 1 < argc) {
        g_free(st->test_save_to);
        st->test_save_to = g_strdup(argv[++i]);
      } else {
        g_application_command_line_printerr(cmdline, "Unknown or incomplete test option: %s\n", argv[i]);
        g_strfreev(argv);
        st->exit_code = 2;
        return 2;
      }
#else
      /* PL-020: Release builds reject --test-* flags */
      g_application_command_line_printerr(cmdline, "Test hooks are disabled in Release builds (%s)\n", argv[i]);
      g_strfreev(argv);
      st->exit_code = 2;
      return 2;
#endif
    } else if (argv[i][0] != '-') {
      /* PL-018: Resolve relative paths against caller's working directory */
      GFile *f = g_application_command_line_create_file_for_arg(cmdline, argv[i]);
      g_free(st->open_path);
      st->open_path = f ? g_file_get_path(f) : g_strdup(argv[i]);
      if (f) g_object_unref(f);
    }
  }
  g_strfreev(argv);
  g_application_activate(app);
  return st->exit_code;
}

int main(int argc, char **argv) {
#ifdef __APPLE__
  /* Ensure PangoCairo uses Fontconfig so FcConfigAppFontAddFile(Carlito-*.ttf) takes effect on macOS. */
  g_setenv("PANGOCAIRO_BACKEND", "fc", FALSE);
#endif

  GError *err = NULL;
  if (!nl_register_carlito_font(&err)) {
    g_printerr("Font initialization failed: %s\n", err ? err->message : "missing Carlito TTFs");
    g_clear_error(&err);
    return 1;
  }

  AppState st = {0};
  if (!nl_bridge_init(&st.bridge, &err)) {
    g_printerr("Failed to initialize Nightlife core bridge: %s\n",
               err ? err->message : "unknown error");
    g_clear_error(&err);
    return 1;
  }

  AdwApplication *app = adw_application_new("io.nightlife.NightWord",
                                            G_APPLICATION_HANDLES_COMMAND_LINE);
  g_signal_connect(app, "activate", G_CALLBACK(on_activate), &st);
  g_signal_connect(app, "command-line", G_CALLBACK(on_command_line), &st);

  int rc = g_application_run(G_APPLICATION(app), argc, argv);
  if (st.exit_code != 0) rc = st.exit_code;

  g_object_unref(app);
  g_free(st.open_path);
  g_free(st.test_insert);
  g_free(st.test_save_to);
  nl_bridge_shutdown(&st.bridge);
  return rc;
}
