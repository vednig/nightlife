#ifndef NL_JSON_H
#define NL_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Minimal strict JSON parser and typed decoders for Nightlife bridge payloads:
 * display list (nl_doc_layout), fidelity report (nl_doc_fidelity_report),
 * and command registry (nl_command_list).
 */

typedef struct {
  int32_t x;
  int32_t w;
  char *text;
  size_t text_len;
  uint64_t byte_start;
  char *font;
  int32_t size;
  bool bold;
  bool italic;
  bool underline;
  int32_t *advances;
  size_t n_advances;
} NlLayoutRun;

typedef struct {
  uint64_t para;
  int32_t y;
  int32_t baseline;
  int32_t h;
  bool soft_break_after;
  NlLayoutRun *runs;
  size_t n_runs;
} NlLayoutLine;

typedef struct {
  char *kind;
  uint64_t para_after;
  int32_t y;
  int32_t h;
  char *label;
} NlLayoutBlock;

typedef struct {
  int32_t version;
  int32_t page_w;
  int32_t page_h;
  int32_t page_margin;
  int32_t margin_top;
  int32_t margin_right;
  int32_t margin_bottom;
  int32_t margin_left;
  uint64_t pages;
  uint64_t total_h;
  uint64_t rev;
  NlLayoutLine *lines;
  size_t n_lines;
  NlLayoutBlock *blocks;
  size_t n_blocks;
} NlDisplayList;

typedef struct {
  char *construct;
  uint64_t count;
  char *handling;
  char *location;
} NlUnsupportedConstruct;

typedef struct {
  char *format;
  char *level;
  char **preserved_parts;
  size_t n_preserved_parts;
  NlUnsupportedConstruct *unsupported;
  size_t n_unsupported;
  bool content_loss;
} NlFidelityReport;

typedef struct {
  char *command_id;
  char *label;
  char *shortcut_win;
  char *shortcut_mac;
  char *tab;
  char *group;
  char *milestone;
} NlCommandEntry;

typedef struct {
  NlCommandEntry *entries;
  size_t n_entries;
} NlCommandList;

bool nl_parse_display_list(const char *json, size_t len, NlDisplayList *out, char **err_msg);
void nl_display_list_free(NlDisplayList *dl);

bool nl_parse_fidelity_report(const char *json, size_t len, NlFidelityReport *out, char **err_msg);
void nl_fidelity_report_free(NlFidelityReport *rep);

bool nl_parse_command_list(const char *json, size_t len, NlCommandList *out, char **err_msg);
void nl_command_list_free(NlCommandList *list);

#endif /* NL_JSON_H */
