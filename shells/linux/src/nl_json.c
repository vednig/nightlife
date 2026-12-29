#include "nl_json.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
  JV_NULL,
  JV_BOOL,
  JV_NUMBER,
  JV_STRING,
  JV_ARRAY,
  JV_OBJECT
} JvType;

typedef struct Jv Jv;

typedef struct {
  char *key;
  Jv *val;
} JvPair;

struct Jv {
  JvType type;
  union {
    bool boolean;
    double number;
    struct {
      char *ptr;
      size_t len;
    } str;
    struct {
      Jv **items;
      size_t len;
      size_t cap;
    } arr;
    struct {
      JvPair *pairs;
      size_t len;
      size_t cap;
    } obj;
  } u;
};

typedef struct {
  const char *p;
  const char *end;
  char *err;
} JsonCursor;

static char *nl_strdup_n(const char *s, size_t n) {
  char *out = malloc(n + 1);
  if (!out) return NULL;
  if (n > 0) memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static void set_err(JsonCursor *c, const char *msg) {
  if (!c->err) {
    c->err = nl_strdup_n(msg, strlen(msg));
  }
}

static void skip_ws(JsonCursor *c) {
  while (c->p < c->end) {
    char ch = *c->p;
    if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
      c->p++;
    } else {
      break;
    }
  }
}

static void jv_free(Jv *v) {
  if (!v) return;
  switch (v->type) {
    case JV_STRING:
      free(v->u.str.ptr);
      break;
    case JV_ARRAY:
      for (size_t i = 0; i < v->u.arr.len; i++) jv_free(v->u.arr.items[i]);
      free(v->u.arr.items);
      break;
    case JV_OBJECT:
      for (size_t i = 0; i < v->u.obj.len; i++) {
        free(v->u.obj.pairs[i].key);
        jv_free(v->u.obj.pairs[i].val);
      }
      free(v->u.obj.pairs);
      break;
    default:
      break;
  }
  free(v);
}

static bool parse_hex4(const char *p, uint32_t *out) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) {
    char ch = p[i];
    v <<= 4;
    if (ch >= '0' && ch <= '9') v |= (uint32_t)(ch - '0');
    else if (ch >= 'a' && ch <= 'f') v |= (uint32_t)(10 + ch - 'a');
    else if (ch >= 'A' && ch <= 'F') v |= (uint32_t)(10 + ch - 'A');
    else return false;
  }
  *out = v;
  return true;
}

static bool append_utf8(char **buf, size_t *len, size_t *cap, uint32_t cp) {
  char tmp[4];
  size_t n = 0;
  if (cp <= 0x7Fu) {
    tmp[0] = (char)cp;
    n = 1;
  } else if (cp <= 0x7FFu) {
    tmp[0] = (char)(0xC0u | (cp >> 6));
    tmp[1] = (char)(0x80u | (cp & 0x3Fu));
    n = 2;
  } else if (cp <= 0xFFFFu) {
    tmp[0] = (char)(0xE0u | (cp >> 12));
    tmp[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    tmp[2] = (char)(0x80u | (cp & 0x3Fu));
    n = 3;
  } else if (cp <= 0x10FFFFu) {
    tmp[0] = (char)(0xF0u | (cp >> 18));
    tmp[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    tmp[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    tmp[3] = (char)(0x80u | (cp & 0x3Fu));
    n = 4;
  } else {
    return false;
  }
  if (*len + n + 1 > *cap) {
    size_t ncap = (*cap == 0) ? 32 : *cap * 2;
    while (ncap < *len + n + 1) ncap *= 2;
    char *nb = realloc(*buf, ncap);
    if (!nb) return false;
    *buf = nb;
    *cap = ncap;
  }
  memcpy(*buf + *len, tmp, n);
  *len += n;
  (*buf)[*len] = '\0';
  return true;
}

static bool parse_string_raw(JsonCursor *c, char **out_str, size_t *out_len) {
  if (c->p >= c->end || *c->p != '"') {
    set_err(c, "Expected string");
    return false;
  }
  c->p++;
  size_t len = 0, cap = 32;
  char *buf = malloc(cap);
  if (!buf) return false;
  buf[0] = '\0';

  while (c->p < c->end) {
    unsigned char ch = (unsigned char)*c->p++;
    if (ch == '"') {
      *out_str = buf;
      if (out_len) *out_len = len;
      return true;
    }
    if (ch < 0x20) {
      free(buf);
      set_err(c, "Unescaped control char in JSON string");
      return false;
    }
    if (ch == '\\') {
      if (c->p >= c->end) {
        free(buf);
        set_err(c, "Unterminated escape");
        return false;
      }
      char esc = *c->p++;
      switch (esc) {
        case '"': if (!append_utf8(&buf, &len, &cap, '"')) goto oom; break;
        case '\\': if (!append_utf8(&buf, &len, &cap, '\\')) goto oom; break;
        case '/': if (!append_utf8(&buf, &len, &cap, '/')) goto oom; break;
        case 'b': if (!append_utf8(&buf, &len, &cap, '\b')) goto oom; break;
        case 'f': if (!append_utf8(&buf, &len, &cap, '\f')) goto oom; break;
        case 'n': if (!append_utf8(&buf, &len, &cap, '\n')) goto oom; break;
        case 'r': if (!append_utf8(&buf, &len, &cap, '\r')) goto oom; break;
        case 't': if (!append_utf8(&buf, &len, &cap, '\t')) goto oom; break;
        case 'u': {
          if (c->end - c->p < 4) {
            free(buf);
            set_err(c, "Incomplete \\u escape");
            return false;
          }
          uint32_t cp = 0;
          if (!parse_hex4(c->p, &cp)) {
            free(buf);
            set_err(c, "Invalid hex in \\u escape");
            return false;
          }
          c->p += 4;
          if (cp >= 0xD800u && cp <= 0xDBFFu) {
            if (c->end - c->p >= 6 && c->p[0] == '\\' && c->p[1] == 'u') {
              uint32_t lo = 0;
              if (parse_hex4(c->p + 2, &lo) && lo >= 0xDC00u && lo <= 0xDFFFu) {
                c->p += 6;
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
              }
            }
          }
          if (!append_utf8(&buf, &len, &cap, cp)) goto oom;
          break;
        }
        default:
          free(buf);
          set_err(c, "Invalid JSON escape");
          return false;
      }
    } else {
      if (len + 2 > cap) {
        size_t ncap = cap * 2;
        char *nb = realloc(buf, ncap);
        if (!nb) goto oom;
        buf = nb;
        cap = ncap;
      }
      buf[len++] = (char)ch;
      buf[len] = '\0';
    }
  }
  free(buf);
  set_err(c, "Unterminated string");
  return false;
oom:
  free(buf);
  set_err(c, "Out of memory");
  return false;
}

static Jv *parse_value(JsonCursor *c, int depth);

static Jv *parse_array(JsonCursor *c, int depth) {
  c->p++; /* '[' */
  Jv *arr = calloc(1, sizeof(Jv));
  if (!arr) return NULL;
  arr->type = JV_ARRAY;
  skip_ws(c);
  if (c->p < c->end && *c->p == ']') {
    c->p++;
    return arr;
  }
  while (c->p < c->end) {
    Jv *item = parse_value(c, depth + 1);
    if (!item) {
      jv_free(arr);
      return NULL;
    }
    if (arr->u.arr.len == arr->u.arr.cap) {
      size_t ncap = arr->u.arr.cap == 0 ? 8 : arr->u.arr.cap * 2;
      Jv **ni = realloc(arr->u.arr.items, ncap * sizeof(Jv *));
      if (!ni) {
        jv_free(item);
        jv_free(arr);
        return NULL;
      }
      arr->u.arr.items = ni;
      arr->u.arr.cap = ncap;
    }
    arr->u.arr.items[arr->u.arr.len++] = item;
    skip_ws(c);
    if (c->p < c->end && *c->p == ',') {
      c->p++;
      skip_ws(c);
    } else if (c->p < c->end && *c->p == ']') {
      c->p++;
      return arr;
    } else {
      break;
    }
  }
  set_err(c, "Malformed array");
  jv_free(arr);
  return NULL;
}

static Jv *parse_object(JsonCursor *c, int depth) {
  c->p++; /* '{' */
  Jv *obj = calloc(1, sizeof(Jv));
  if (!obj) return NULL;
  obj->type = JV_OBJECT;
  skip_ws(c);
  if (c->p < c->end && *c->p == '}') {
    c->p++;
    return obj;
  }
  while (c->p < c->end) {
    skip_ws(c);
    char *key = NULL;
    if (!parse_string_raw(c, &key, NULL)) {
      jv_free(obj);
      return NULL;
    }
    skip_ws(c);
    if (c->p >= c->end || *c->p != ':') {
      free(key);
      set_err(c, "Expected ':' in object");
      jv_free(obj);
      return NULL;
    }
    c->p++;
    Jv *val = parse_value(c, depth + 1);
    if (!val) {
      free(key);
      jv_free(obj);
      return NULL;
    }
    if (obj->u.obj.len == obj->u.obj.cap) {
      size_t ncap = obj->u.obj.cap == 0 ? 8 : obj->u.obj.cap * 2;
      JvPair *np = realloc(obj->u.obj.pairs, ncap * sizeof(JvPair));
      if (!np) {
        free(key);
        jv_free(val);
        jv_free(obj);
        return NULL;
      }
      obj->u.obj.pairs = np;
      obj->u.obj.cap = ncap;
    }
    obj->u.obj.pairs[obj->u.obj.len++] = (JvPair){.key = key, .val = val};
    skip_ws(c);
    if (c->p < c->end && *c->p == ',') {
      c->p++;
    } else if (c->p < c->end && *c->p == '}') {
      c->p++;
      return obj;
    } else {
      break;
    }
  }
  set_err(c, "Malformed object");
  jv_free(obj);
  return NULL;
}

static Jv *parse_value(JsonCursor *c, int depth) {
  if (depth > 64) {
    set_err(c, "JSON nesting too deep");
    return NULL;
  }
  skip_ws(c);
  if (c->p >= c->end) {
    set_err(c, "Unexpected end of JSON");
    return NULL;
  }
  char ch = *c->p;
  if (ch == '{') return parse_object(c, depth);
  if (ch == '[') return parse_array(c, depth);
  if (ch == '"') {
    char *s = NULL;
    size_t slen = 0;
    if (!parse_string_raw(c, &s, &slen)) return NULL;
    Jv *v = calloc(1, sizeof(Jv));
    if (!v) { free(s); return NULL; }
    v->type = JV_STRING;
    v->u.str.ptr = s;
    v->u.str.len = slen;
    return v;
  }
  if (c->end - c->p >= 4 && memcmp(c->p, "true", 4) == 0) {
    c->p += 4;
    Jv *v = calloc(1, sizeof(Jv));
    if (!v) return NULL;
    v->type = JV_BOOL;
    v->u.boolean = true;
    return v;
  }
  if (c->end - c->p >= 5 && memcmp(c->p, "false", 5) == 0) {
    c->p += 5;
    Jv *v = calloc(1, sizeof(Jv));
    if (!v) return NULL;
    v->type = JV_BOOL;
    v->u.boolean = false;
    return v;
  }
  if (c->end - c->p >= 4 && memcmp(c->p, "null", 4) == 0) {
    c->p += 4;
    Jv *v = calloc(1, sizeof(Jv));
    if (!v) return NULL;
    v->type = JV_NULL;
    return v;
  }
  if (ch == '-' || (ch >= '0' && ch <= '9')) {
    const char *start = c->p;
    size_t rem = (size_t)(c->end - start);
    char tmp[128];
    size_t copy_len = 0;
    while (copy_len < rem && copy_len < sizeof(tmp) - 1) {
      char nc = start[copy_len];
      if ((nc >= '0' && nc <= '9') || nc == '-' || nc == '+' || nc == '.' ||
          nc == 'e' || nc == 'E') {
        tmp[copy_len++] = nc;
      } else {
        break;
      }
    }
    tmp[copy_len] = '\0';
    char *endptr = NULL;
    double num = strtod(tmp, &endptr);
    if (endptr == tmp) {
      set_err(c, "Invalid number");
      return NULL;
    }
    c->p += (endptr - tmp);
    Jv *v = calloc(1, sizeof(Jv));
    if (!v) return NULL;
    v->type = JV_NUMBER;
    v->u.number = num;
    return v;
  }
  set_err(c, "Unexpected token in JSON");
  return NULL;
}

static Jv *parse_json(const char *json, size_t len, char **err_msg) {
  if (!json) {
    if (err_msg) *err_msg = nl_strdup_n("Null JSON input", 15);
    return NULL;
  }
  JsonCursor c = {.p = json, .end = json + len, .err = NULL};
  Jv *root = parse_value(&c, 0);
  if (!root) {
    if (err_msg) *err_msg = c.err ? c.err : nl_strdup_n("JSON parse failed", 17);
    else free(c.err);
    return NULL;
  }
  skip_ws(&c);
  if (c.p != c.end) {
    jv_free(root);
    if (err_msg) *err_msg = nl_strdup_n("Trailing JSON data", 18);
    free(c.err);
    return NULL;
  }
  free(c.err);
  return root;
}

static const Jv *obj_get(const Jv *obj, const char *key) {
  if (!obj || obj->type != JV_OBJECT) return NULL;
  for (size_t i = 0; i < obj->u.obj.len; i++) {
    if (strcmp(obj->u.obj.pairs[i].key, key) == 0) {
      return obj->u.obj.pairs[i].val;
    }
  }
  return NULL;
}

static int32_t jv_int32(const Jv *v, int32_t def) {
  if (!v) return def;
  if (v->type == JV_NUMBER) return (int32_t)v->u.number;
  if (v->type == JV_BOOL) return v->u.boolean ? 1 : 0;
  return def;
}

static uint64_t jv_u64(const Jv *v, uint64_t def) {
  if (!v || v->type != JV_NUMBER || v->u.number < 0) return def;
  return (uint64_t)v->u.number;
}

static bool jv_bool(const Jv *v, bool def) {
  if (!v) return def;
  if (v->type == JV_BOOL) return v->u.boolean;
  if (v->type == JV_NUMBER) return v->u.number != 0;
  return def;
}

static char *jv_strdup(const Jv *v, const char *def) {
  if (v && v->type == JV_STRING) {
    return nl_strdup_n(v->u.str.ptr, v->u.str.len);
  }
  return def ? nl_strdup_n(def, strlen(def)) : NULL;
}

bool nl_parse_display_list(const char *json, size_t len, NlDisplayList *out, char **err_msg) {
  memset(out, 0, sizeof(*out));
  Jv *root = parse_json(json, len, err_msg);
  if (!root) return false;
  if (root->type != JV_OBJECT) {
    jv_free(root);
    if (err_msg) *err_msg = nl_strdup_n("Display list root must be object", 32);
    return false;
  }

  out->version = jv_int32(obj_get(root, "v"), 1);
  const Jv *page = obj_get(root, "page");
  out->page_w = jv_int32(obj_get(page, "w"), 612000);
  out->page_h = jv_int32(obj_get(page, "h"), 792000);
  out->page_margin = jv_int32(obj_get(page, "margin"), 72000);
  const Jv *margins = obj_get(page, "margins");
  out->margin_top = jv_int32(obj_get(margins, "top"), out->page_margin);
  out->margin_right = jv_int32(obj_get(margins, "right"), out->page_margin);
  out->margin_bottom = jv_int32(obj_get(margins, "bottom"), out->page_margin);
  out->margin_left = jv_int32(obj_get(margins, "left"), out->page_margin);
  if (!obj_get(page, "margin") && margins) out->page_margin = out->margin_left;
  out->pages = jv_u64(obj_get(root, "pages"), 1);
  if (out->pages == 0) out->pages = 1;
  out->total_h = jv_u64(obj_get(root, "total_h"), 0);
  out->rev = jv_u64(obj_get(root, "rev"), 0);

  const Jv *lines = obj_get(root, "lines");
  if (lines && lines->type == JV_ARRAY && lines->u.arr.len > 0) {
    out->n_lines = lines->u.arr.len;
    out->lines = calloc(out->n_lines, sizeof(NlLayoutLine));
    if (!out->lines) goto fail;

    for (size_t li = 0; li < out->n_lines; li++) {
      const Jv *jl = lines->u.arr.items[li];
      NlLayoutLine *line = &out->lines[li];
      line->para = jv_u64(obj_get(jl, "para"), 0);
      line->y = jv_int32(obj_get(jl, "y"), 0);
      line->baseline = jv_int32(obj_get(jl, "baseline"), 0);
      line->h = jv_int32(obj_get(jl, "h"), 16000);
      line->soft_break_after = jv_bool(obj_get(jl, "soft_break_after"), false);

      const Jv *runs = obj_get(jl, "runs");
      if (runs && runs->type == JV_ARRAY && runs->u.arr.len > 0) {
        line->n_runs = runs->u.arr.len;
        line->runs = calloc(line->n_runs, sizeof(NlLayoutRun));
        if (!line->runs) goto fail;

        for (size_t ri = 0; ri < line->n_runs; ri++) {
          const Jv *jr = runs->u.arr.items[ri];
          NlLayoutRun *run = &line->runs[ri];
          run->x = jv_int32(obj_get(jr, "x"), 0);
          run->w = jv_int32(obj_get(jr, "w"), 0);
          const Jv *jtxt = obj_get(jr, "text");
          if (jtxt && jtxt->type == JV_STRING) {
            run->text = nl_strdup_n(jtxt->u.str.ptr, jtxt->u.str.len);
            run->text_len = jtxt->u.str.len;
          } else {
            run->text = nl_strdup_n("", 0);
            run->text_len = 0;
          }
          run->byte_start = jv_u64(obj_get(jr, "byte_start"), 0);
          run->font = jv_strdup(obj_get(jr, "font"), "Carlito");
          run->size = jv_int32(obj_get(jr, "size"), 11000);
          run->bold = jv_bool(obj_get(jr, "b"), false);
          run->italic = jv_bool(obj_get(jr, "i"), false);
          run->underline = jv_bool(obj_get(jr, "u"), false);

          const Jv *adv = obj_get(jr, "advances");
          if (adv && adv->type == JV_ARRAY && adv->u.arr.len > 0) {
            run->n_advances = adv->u.arr.len;
            run->advances = calloc(run->n_advances, sizeof(int32_t));
            if (!run->advances) goto fail;
            for (size_t ai = 0; ai < run->n_advances; ai++) {
              run->advances[ai] = jv_int32(adv->u.arr.items[ai], 0);
            }
          }
        }
      }
    }
  }

  const Jv *blocks = obj_get(root, "blocks");
  if (blocks && blocks->type == JV_ARRAY && blocks->u.arr.len > 0) {
    out->n_blocks = blocks->u.arr.len;
    out->blocks = calloc(out->n_blocks, sizeof(NlLayoutBlock));
    if (!out->blocks) goto fail;
    for (size_t bi = 0; bi < out->n_blocks; bi++) {
      const Jv *jb = blocks->u.arr.items[bi];
      out->blocks[bi].kind = jv_strdup(obj_get(jb, "kind"), "block");
      out->blocks[bi].para_after = jv_u64(obj_get(jb, "para_after"), 0);
      out->blocks[bi].y = jv_int32(obj_get(jb, "y"), 0);
      out->blocks[bi].h = jv_int32(obj_get(jb, "h"), 24000);
      out->blocks[bi].label = jv_strdup(obj_get(jb, "label"), "Non-editable block (preserved on save)");
    }
  }

  jv_free(root);
  return true;
fail:
  jv_free(root);
  nl_display_list_free(out);
  if (err_msg) *err_msg = nl_strdup_n("Out of memory decoding display list", 35);
  return false;
}

void nl_display_list_free(NlDisplayList *dl) {
  if (!dl) return;
  for (size_t li = 0; li < dl->n_lines; li++) {
    NlLayoutLine *line = &dl->lines[li];
    for (size_t ri = 0; ri < line->n_runs; ri++) {
      free(line->runs[ri].text);
      free(line->runs[ri].font);
      free(line->runs[ri].advances);
    }
    free(line->runs);
  }
  free(dl->lines);
  for (size_t bi = 0; bi < dl->n_blocks; bi++) {
    free(dl->blocks[bi].kind);
    free(dl->blocks[bi].label);
  }
  free(dl->blocks);
  memset(dl, 0, sizeof(*dl));
}

bool nl_parse_fidelity_report(const char *json, size_t len, NlFidelityReport *out, char **err_msg) {
  memset(out, 0, sizeof(*out));
  Jv *root = parse_json(json, len, err_msg);
  if (!root) return false;
  if (root->type != JV_OBJECT) {
    jv_free(root);
    if (err_msg) *err_msg = nl_strdup_n("Fidelity report root must be object", 35);
    return false;
  }

  out->format = jv_strdup(obj_get(root, "format"), "docx");
  out->level = jv_strdup(obj_get(root, "level"), "F1");
  out->content_loss = jv_bool(obj_get(root, "content_loss"), false);

  const Jv *parts = obj_get(root, "preserved_parts");
  if (parts && parts->type == JV_ARRAY && parts->u.arr.len > 0) {
    out->n_preserved_parts = parts->u.arr.len;
    out->preserved_parts = calloc(out->n_preserved_parts, sizeof(char *));
    if (!out->preserved_parts) goto fail;
    for (size_t i = 0; i < out->n_preserved_parts; i++) {
      out->preserved_parts[i] = jv_strdup(parts->u.arr.items[i], "");
    }
  }

  const Jv *unsup = obj_get(root, "unsupported");
  if (unsup && unsup->type == JV_ARRAY && unsup->u.arr.len > 0) {
    out->n_unsupported = unsup->u.arr.len;
    out->unsupported = calloc(out->n_unsupported, sizeof(NlUnsupportedConstruct));
    if (!out->unsupported) goto fail;
    for (size_t i = 0; i < out->n_unsupported; i++) {
      const Jv *item = unsup->u.arr.items[i];
      out->unsupported[i].construct = jv_strdup(obj_get(item, "construct"), "unknown");
      out->unsupported[i].count = jv_u64(obj_get(item, "count"), 1);
      out->unsupported[i].handling = jv_strdup(obj_get(item, "handling"), "preserved-verbatim");
      out->unsupported[i].location = jv_strdup(obj_get(item, "location"), "");
    }
  }

  jv_free(root);
  return true;
fail:
  jv_free(root);
  nl_fidelity_report_free(out);
  if (err_msg) *err_msg = nl_strdup_n("Out of memory decoding fidelity report", 38);
  return false;
}

void nl_fidelity_report_free(NlFidelityReport *rep) {
  if (!rep) return;
  free(rep->format);
  free(rep->level);
  for (size_t i = 0; i < rep->n_preserved_parts; i++) free(rep->preserved_parts[i]);
  free(rep->preserved_parts);
  for (size_t i = 0; i < rep->n_unsupported; i++) {
    free(rep->unsupported[i].construct);
    free(rep->unsupported[i].handling);
    free(rep->unsupported[i].location);
  }
  free(rep->unsupported);
  memset(rep, 0, sizeof(*rep));
}

bool nl_parse_command_list(const char *json, size_t len, NlCommandList *out, char **err_msg) {
  memset(out, 0, sizeof(*out));
  Jv *root = parse_json(json, len, err_msg);
  if (!root) return false;

  const Jv *arr = NULL;
  if (root->type == JV_ARRAY) {
    arr = root;
  } else if (root->type == JV_OBJECT) {
    arr = obj_get(root, "commands");
  }
  if (!arr || arr->type != JV_ARRAY) {
    jv_free(root);
    if (err_msg) *err_msg = nl_strdup_n("Command list must be array or {commands:[]}", 44);
    return false;
  }

  if (arr->u.arr.len > 0) {
    out->n_entries = arr->u.arr.len;
    out->entries = calloc(out->n_entries, sizeof(NlCommandEntry));
    if (!out->entries) {
      jv_free(root);
      return false;
    }
    for (size_t i = 0; i < out->n_entries; i++) {
      const Jv *item = arr->u.arr.items[i];
      const Jv *jid = obj_get(item, "id");
      if (!jid) jid = obj_get(item, "command_id");
      out->entries[i].command_id = jv_strdup(jid, "");
      out->entries[i].label = jv_strdup(obj_get(item, "label"), "");

      const Jv *jsc = obj_get(item, "shortcut");
      if (jsc && jsc->type == JV_OBJECT) {
        out->entries[i].shortcut_win = jv_strdup(obj_get(jsc, "default"), "-");
        out->entries[i].shortcut_mac = jv_strdup(obj_get(jsc, "apple"), "-");
      } else {
        out->entries[i].shortcut_win = jv_strdup(obj_get(item, "shortcut_win"), "-");
        out->entries[i].shortcut_mac = jv_strdup(obj_get(item, "shortcut_mac"), "-");
      }
      out->entries[i].tab = jv_strdup(obj_get(item, "tab"), "");
      out->entries[i].group = jv_strdup(obj_get(item, "group"), "");
      out->entries[i].milestone = jv_strdup(obj_get(item, "milestone"), "");
    }
  }

  jv_free(root);
  return true;
}

void nl_command_list_free(NlCommandList *list) {
  if (!list) return;
  for (size_t i = 0; i < list->n_entries; i++) {
    free(list->entries[i].command_id);
    free(list->entries[i].label);
    free(list->entries[i].shortcut_win);
    free(list->entries[i].shortcut_mac);
    free(list->entries[i].tab);
    free(list->entries[i].group);
    free(list->entries[i].milestone);
  }
  free(list->entries);
  memset(list, 0, sizeof(*list));
}
