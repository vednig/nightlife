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

static void register_app_icons_and_css(const char *argv0) {
  GdkDisplay *display = gdk_display_get_default();
  if (!display) return;

  GtkIconTheme *theme = gtk_icon_theme_get_for_display(display);
  char *exe_dir = argv0 ? g_path_get_dirname(argv0) : g_strdup(".");
  const char *candidates[] = {
      "assets/icons",
      "../assets/icons",
      "shells/linux/assets/icons",
      "../../shells/linux/assets/icons",
  };
  for (size_t i = 0; i < G_N_ELEMENTS(candidates); i++) {
    char *p = g_path_is_absolute(candidates[i])
                  ? g_strdup(candidates[i])
                  : g_build_filename(exe_dir, candidates[i], NULL);
    if (g_file_test(p, G_FILE_TEST_IS_DIR)) {
      gtk_icon_theme_add_search_path(theme, p);
    }
    g_free(p);
    if (g_file_test(candidates[i], G_FILE_TEST_IS_DIR)) {
      gtk_icon_theme_add_search_path(theme, candidates[i]);
    }
  }

  /* Load CSS using Libadwaita named colors only (zero hard-coded colors) */
  const char *css_candidates[] = {
      "assets/style.css",
      "../assets/style.css",
      "shells/linux/assets/style.css",
      "../../shells/linux/assets/style.css",
  };
  GtkCssProvider *provider = gtk_css_provider_new();
  bool loaded = false;
  for (size_t i = 0; i < G_N_ELEMENTS(css_candidates) && !loaded; i++) {
    char *p = g_build_filename(exe_dir, css_candidates[i], NULL);
    if (g_file_test(p, G_FILE_TEST_IS_REGULAR)) {
      gtk_css_provider_load_from_path(provider, p);
      loaded = true;
    } else if (g_file_test(css_candidates[i], G_FILE_TEST_IS_REGULAR)) {
      gtk_css_provider_load_from_path(provider, css_candidates[i]);
      loaded = true;
    }
    g_free(p);
  }
  if (!loaded) {
    static const char *fallback_css =
        ".nl-tab-strip { padding: 4px 12px; background-color: @headerbar_bg_color; border-bottom: 1px solid @borders; }"
        ".nl-ribbon-bar { padding: 6px 12px; background-color: @window_bg_color; }"
        ".nl-status-bar { padding: 4px 12px; background-color: @window_bg_color; color: @window_fg_color; font-size: 0.85em; }"
        "nightword-canvas { background-color: shade(@window_bg_color, 0.94); color: @view_fg_color; }"
        "nightword-canvas:focus { outline: 2px solid @accent_color; outline-offset: -2px; }"
        ".nl-probe-paper-bg { color: @view_bg_color; }"
        ".nl-probe-paper-fg { color: @view_fg_color; }"
        ".nl-probe-accent { color: @accent_color; }"
        ".nl-probe-border { color: @borders; }";
    gtk_css_provider_load_from_string(provider, fallback_css);
  }
  gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(provider),
                                             GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);
  g_free(exe_dir);
}

static gboolean on_smoke_quit_timeout(gpointer user_data) {
  GApplication *app = G_APPLICATION(user_data);
  g_application_quit(app);
  return G_SOURCE_REMOVE;
}

static void on_activate(GApplication *app, gpointer user_data) {
  AppState *st = (AppState *)user_data;

  adw_style_manager_set_color_scheme(adw_style_manager_get_default(), ADW_COLOR_SCHEME_DEFAULT);
  register_app_icons_and_css(g_get_prgname());

  GtkWidget *win = night_word_window_new(ADW_APPLICATION(app), &st->bridge);
  gtk_window_set_icon_name(GTK_WINDOW(win), "io.nightlife.NightWord");

  if (st->open_path) {
    GError *err = NULL;
    if (!night_word_window_open_path(NIGHT_WORD_WINDOW(win), st->open_path, &err)) {
      g_printerr("Failed to open %s: %s\n", st->open_path, err ? err->message : "unknown error");
      g_clear_error(&err);
      st->exit_code = 1;
    }
  }

  gtk_window_present(GTK_WINDOW(win));

  if (st->test_insert || st->test_save_to) {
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
    g_timeout_add(150, on_smoke_quit_timeout, app);
  } else if (st->smoke_test) {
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
    } else if (strcmp(argv[i], "--test-bold") == 0) {
      st->test_bold = true;
    } else if (strcmp(argv[i], "--test-insert") == 0 && i + 1 < argc) {
      g_free(st->test_insert);
      st->test_insert = g_strdup(argv[++i]);
    } else if (strcmp(argv[i], "--test-save-to") == 0 && i + 1 < argc) {
      g_free(st->test_save_to);
      st->test_save_to = g_strdup(argv[++i]);
    } else if (argv[i][0] != '-') {
      g_free(st->open_path);
      st->open_path = g_strdup(argv[i]);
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
  nl_register_carlito_font(argv[0]);

  AppState st = {0};
  GError *err = NULL;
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
