/*
 * TEST-ONLY FAKE CORE (NIGHTLIFE_FAKE_CORE).
 *
 * Implements bridge/include/nightlife.h (Bridge ABI v1.0) so the GTK shell can
 * compile, run tests, and click through before the real Blood staticlib lands
 * in bridge/out/. MUST be excluded from Release builds.
 */

#include "nightlife.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define NL_FAKE_MAX_UNDO 100u

typedef struct {
  uint8_t *bytes;
  size_t len;
} FakeBuf;

typedef struct {
  char *text;
  size_t len;
  uint8_t *fmt; /* per-byte format flags: bit 0=B, bit 1=I, bit 2=U */
} FakePara;

typedef struct {
  FakePara *paras;
  size_t n_paras;
} FakeSnapshot;

typedef struct {
  char *name;
  uint8_t *data;
  size_t len;
} FakeZipPart;

typedef struct {
  char *construct;
  uint64_t count;
  char *handling;
  char *location;
} FakeUnsupported;

typedef struct {
  FakeSnapshot cur;
  FakeSnapshot undo_stack[NL_FAKE_MAX_UNDO];
  size_t n_undo;
  FakeSnapshot redo_stack[NL_FAKE_MAX_UNDO];
  size_t n_redo;
  bool dirty;
  bool has_saved_once;
  uint64_t edit_gen;
  uint64_t saved_gen;
  uint64_t layout_rev;
  bool in_txn;
  uint64_t active_txn_id;
  FakeSnapshot txn_pre_snapshot;

  FakeZipPart *preserved_parts;
  size_t n_preserved_parts;
  FakeUnsupported *unsupported;
  size_t n_unsupported;
  bool content_loss;
  char *format;
  char *level;
} FakeDoc;

typedef struct {
  uint64_t id;
  FakeBuf buf;
} FakeBufSlot;

typedef struct {
  uint64_t id;
  FakeDoc *doc;
} FakeDocSlot;

typedef struct {
  uint64_t id;
  uint64_t doc_id;
} FakeTxnSlot;

typedef struct {
  uint64_t id;
  char *last_error;
  FakeBufSlot *bufs;
  size_t n_bufs;
  FakeDocSlot *docs;
  size_t n_docs;
  FakeTxnSlot *txns;
  size_t n_txns;
  uint64_t next_id;
} FakeCtx;

static FakeCtx *g_ctxs = NULL;
static size_t g_n_ctxs = 0;
static uint64_t g_next_ctx_id = 1;

static int32_t g_fake_trap_code = 0;
static char g_fake_trap_msg[256] = {0};

int32_t blood_last_trap_code(void) {
  return g_fake_trap_code;
}

const char *blood_last_trap_msg(void) {
  return g_fake_trap_msg[0] ? g_fake_trap_msg : "";
}

int32_t blood_thread_enter(void) {
  return 0;
}

void blood_thread_leave(void) {
}

static char *xstrdup_n(const char *s, size_t n) {
  char *p = malloc(n + 1);
  if (!p) return NULL;
  if (n > 0) memcpy(p, s, n);
  p[n] = '\0';
  return p;
}

static void set_ctx_err(FakeCtx *ctx, const char *msg) {
  if (!ctx) return;
  free(ctx->last_error);
  ctx->last_error = msg ? xstrdup_n(msg, strlen(msg)) : NULL;
}

static FakeCtx *find_ctx(uint64_t ctx_id) {
  if (ctx_id == 0) return NULL;
  for (size_t i = 0; i < g_n_ctxs; i++) {
    if (g_ctxs[i].id == ctx_id) return &g_ctxs[i];
  }
  return NULL;
}

static FakeDoc *find_doc(FakeCtx *ctx, uint64_t doc_id) {
  if (!ctx || doc_id == 0) return NULL;
  for (size_t i = 0; i < ctx->n_docs; i++) {
    if (ctx->docs[i].id == doc_id) return ctx->docs[i].doc;
  }
  return NULL;
}

static FakeTxnSlot *find_txn(FakeCtx *ctx, uint64_t txn_id) {
  if (!ctx || txn_id == 0) return NULL;
  for (size_t i = 0; i < ctx->n_txns; i++) {
    if (ctx->txns[i].id == txn_id) return &ctx->txns[i];
  }
  return NULL;
}

static bool valid_utf8(const uint8_t *s, size_t len) {
  size_t i = 0;
  while (i < len) {
    uint8_t c = s[i];
    if (c < 0x80) {
      i += 1;
    } else if ((c & 0xE0) == 0xC0) {
      if (i + 1 >= len || (s[i + 1] & 0xC0) != 0x80 || c < 0xC2) return false;
      i += 2;
    } else if ((c & 0xF0) == 0xE0) {
      if (i + 2 >= len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80) return false;
      uint32_t cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F);
      if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
      i += 3;
    } else if ((c & 0xF8) == 0xF0) {
      if (i + 3 >= len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80 ||
          (s[i + 3] & 0xC0) != 0x80) return false;
      uint32_t cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(s[i + 1] & 0x3F) << 12) |
                    ((uint32_t)(s[i + 2] & 0x3F) << 6) | (s[i + 3] & 0x3F);
      if (cp < 0x10000 || cp > 0x10FFFF) return false;
      i += 4;
    } else {
      return false;
    }
  }
  return true;
}

static bool is_utf8_boundary(const char *s, size_t len, size_t off) {
  if (off > len) return false;
  if (off == 0 || off == len) return true;
  return (((uint8_t)s[off]) & 0xC0u) != 0x80u;
}

static void free_snapshot(FakeSnapshot *snap) {
  if (!snap) return;
  for (size_t i = 0; i < snap->n_paras; i++) {
    free(snap->paras[i].text);
    free(snap->paras[i].fmt);
  }
  free(snap->paras);
  snap->paras = NULL;
  snap->n_paras = 0;
}

static FakeSnapshot clone_snapshot(const FakeSnapshot *src) {
  FakeSnapshot dst = {0};
  if (src->n_paras == 0) return dst;
  dst.n_paras = src->n_paras;
  dst.paras = calloc(dst.n_paras, sizeof(FakePara));
  for (size_t i = 0; i < dst.n_paras; i++) {
    size_t l = src->paras[i].len;
    dst.paras[i].len = l;
    dst.paras[i].text = xstrdup_n(src->paras[i].text ? src->paras[i].text : "", l);
    if (l > 0) {
      dst.paras[i].fmt = malloc(l);
      memcpy(dst.paras[i].fmt, src->paras[i].fmt, l);
    }
  }
  return dst;
}

static void free_doc(FakeDoc *doc) {
  if (!doc) return;
  free_snapshot(&doc->cur);
  free_snapshot(&doc->txn_pre_snapshot);
  for (size_t i = 0; i < doc->n_undo; i++) free_snapshot(&doc->undo_stack[i]);
  for (size_t i = 0; i < doc->n_redo; i++) free_snapshot(&doc->redo_stack[i]);
  for (size_t i = 0; i < doc->n_preserved_parts; i++) {
    free(doc->preserved_parts[i].name);
    free(doc->preserved_parts[i].data);
  }
  free(doc->preserved_parts);
  for (size_t i = 0; i < doc->n_unsupported; i++) {
    free(doc->unsupported[i].construct);
    free(doc->unsupported[i].handling);
    free(doc->unsupported[i].location);
  }
  free(doc->unsupported);
  free(doc->format);
  free(doc->level);
  free(doc);
}

static int32_t alloc_buf(FakeCtx *ctx, const uint8_t *data, size_t len, uint64_t *out_buf) {
  FakeBufSlot *nb = realloc(ctx->bufs, (ctx->n_bufs + 1) * sizeof(FakeBufSlot));
  if (!nb) return NL_E_INTERNAL;
  ctx->bufs = nb;
  uint64_t id = ctx->next_id++;
  uint8_t *copy = malloc(len > 0 ? len : 1);
  if (!copy) return NL_E_INTERNAL;
  if (len > 0 && data) memcpy(copy, data, len);
  ctx->bufs[ctx->n_bufs++] = (FakeBufSlot){.id = id, .buf = {.bytes = copy, .len = len}};
  *out_buf = id;
  return NL_OK;
}

static int32_t alloc_str_buf(FakeCtx *ctx, const char *s, uint64_t *out_buf) {
  return alloc_buf(ctx, (const uint8_t *)s, s ? strlen(s) : 0, out_buf);
}

/* ---------------- Dynamic string builder ---------------- */

typedef struct {
  char *data;
  size_t len;
  size_t cap;
} StrBuf;

static void sb_append_n(StrBuf *sb, const char *s, size_t n) {
  if (sb->len + n + 1 > sb->cap) {
    size_t ncap = sb->cap == 0 ? 256 : sb->cap * 2;
    while (ncap < sb->len + n + 1) ncap *= 2;
    char *nd = realloc(sb->data, ncap);
    if (!nd) return;
    sb->data = nd;
    sb->cap = ncap;
  }
  if (n > 0) memcpy(sb->data + sb->len, s, n);
  sb->len += n;
  sb->data[sb->len] = '\0';
}

static void sb_append(StrBuf *sb, const char *s) {
  sb_append_n(sb, s, strlen(s));
}

static void sb_append_json_str(StrBuf *sb, const char *s, size_t n) {
  sb_append_n(sb, "\"", 1);
  for (size_t i = 0; i < n; i++) {
    unsigned char ch = (unsigned char)s[i];
    if (ch == '"') sb_append(sb, "\\\"");
    else if (ch == '\\') sb_append(sb, "\\\\");
    else if (ch == '\n') sb_append(sb, "\\n");
    else if (ch == '\r') sb_append(sb, "\\r");
    else if (ch == '\t') sb_append(sb, "\\t");
    else if (ch < 0x20) {
      char esc[8];
      snprintf(esc, sizeof(esc), "\\u%04x", ch);
      sb_append(sb, esc);
    } else {
      sb_append_n(sb, (const char *)&ch, 1);
    }
  }
  sb_append_n(sb, "\"", 1);
}

static void sb_append_xml_escaped(StrBuf *sb, const char *s, size_t n) {
  for (size_t i = 0; i < n; i++) {
    char ch = s[i];
    if (ch == '&') sb_append(sb, "&amp;");
    else if (ch == '<') sb_append(sb, "&lt;");
    else if (ch == '>') sb_append(sb, "&gt;");
    else sb_append_n(sb, &ch, 1);
  }
}

/* ---------------- Minimal ZIP reader/writer (zlib) ---------------- */

static uint16_t rd16(const uint8_t *p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFFu);
  p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void wr32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFFu);
  p[1] = (uint8_t)((v >> 8) & 0xFFu);
  p[2] = (uint8_t)((v >> 16) & 0xFFu);
  p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static bool inflate_raw(const uint8_t *src, size_t src_len, size_t expected_len,
                        uint8_t **out_data, size_t *out_len) {
  size_t cap = expected_len > 0 ? expected_len + 16 : 4096;
  uint8_t *dst = malloc(cap);
  if (!dst) return false;
  z_stream zs = {0};
  zs.next_in = (Bytef *)src;
  zs.avail_in = (uInt)src_len;
  if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
    free(dst);
    return false;
  }
  size_t total = 0;
  int rc = Z_OK;
  while (rc == Z_OK) {
    if (total == cap) {
      cap *= 2;
      uint8_t *nd = realloc(dst, cap);
      if (!nd) {
        inflateEnd(&zs);
        free(dst);
        return false;
      }
      dst = nd;
    }
    zs.next_out = dst + total;
    zs.avail_out = (uInt)(cap - total);
    rc = inflate(&zs, Z_NO_FLUSH);
    total = zs.total_out;
  }
  inflateEnd(&zs);
  if (rc != Z_STREAM_END) {
    free(dst);
    return false;
  }
  *out_data = dst;
  *out_len = total;
  return true;
}

static bool parse_zip_parts(const uint8_t *bytes, size_t len, FakeZipPart **out_parts, size_t *out_n) {
  *out_parts = NULL;
  *out_n = 0;
  if (!bytes || len < 22) return false;

  /* Locate End of Central Directory (PK\x05\x06) */
  ssize_t eocd = -1;
  size_t min_off = len > 65557 ? len - 65557 : 0;
  for (ssize_t i = (ssize_t)len - 22; i >= (ssize_t)min_off; i--) {
    if (bytes[i] == 0x50 && bytes[i + 1] == 0x4B && bytes[i + 2] == 0x05 && bytes[i + 3] == 0x06) {
      eocd = i;
      break;
    }
  }
  if (eocd < 0) return false;

  uint16_t count = rd16(bytes + eocd + 10);
  uint32_t cd_size = rd32(bytes + eocd + 12);
  uint32_t cd_off = rd32(bytes + eocd + 16);
  if ((uint64_t)cd_off + cd_size > len) return false;

  FakeZipPart *parts = calloc(count > 0 ? count : 1, sizeof(FakeZipPart));
  if (!parts) return false;
  size_t n_parts = 0;

  size_t pos = cd_off;
  for (uint16_t i = 0; i < count; i++) {
    if (pos + 46 > len) goto fail;
    if (rd32(bytes + pos) != 0x02014B50u) goto fail;
    uint16_t method = rd16(bytes + pos + 10);
    uint32_t comp_size = rd32(bytes + pos + 20);
    uint32_t uncomp_size = rd32(bytes + pos + 24);
    uint16_t fn_len = rd16(bytes + pos + 28);
    uint16_t ex_len = rd16(bytes + pos + 30);
    uint16_t cm_len = rd16(bytes + pos + 32);
    uint32_t lfh_off = rd32(bytes + pos + 42);
    if (pos + 46 + fn_len + ex_len + cm_len > len) goto fail;
    char *name = xstrdup_n((const char *)(bytes + pos + 46), fn_len);
    pos += 46 + fn_len + ex_len + cm_len;

    if ((uint64_t)lfh_off + 30 > len || rd32(bytes + lfh_off) != 0x04034B50u) {
      free(name);
      goto fail;
    }
    uint16_t l_fn = rd16(bytes + lfh_off + 26);
    uint16_t l_ex = rd16(bytes + lfh_off + 28);
    size_t data_off = (size_t)lfh_off + 30 + l_fn + l_ex;
    if (data_off + comp_size > len) {
      free(name);
      goto fail;
    }

    uint8_t *data = NULL;
    size_t data_len = 0;
    if (method == 0) {
      data = malloc(uncomp_size > 0 ? uncomp_size : 1);
      if (uncomp_size > 0) memcpy(data, bytes + data_off, uncomp_size);
      data_len = uncomp_size;
    } else if (method == 8) {
      if (!inflate_raw(bytes + data_off, comp_size, uncomp_size, &data, &data_len)) {
        free(name);
        goto fail;
      }
    } else {
      free(name);
      goto fail;
    }
    parts[n_parts++] = (FakeZipPart){.name = name, .data = data, .len = data_len};
  }
  *out_parts = parts;
  *out_n = n_parts;
  return true;
fail:
  for (size_t i = 0; i < n_parts; i++) {
    free(parts[i].name);
    free(parts[i].data);
  }
  free(parts);
  return false;
}

static void append_bytes(uint8_t **buf, size_t *len, size_t *cap, const void *src, size_t n) {
  if (*len + n > *cap) {
    size_t ncap = (*cap == 0) ? 4096 : *cap * 2;
    while (ncap < *len + n) ncap *= 2;
    uint8_t *nb = realloc(*buf, ncap);
    if (!nb) return;
    *buf = nb;
    *cap = ncap;
  }
  if (n > 0) memcpy(*buf + *len, src, n);
  *len += n;
}

static bool write_zip_parts(const FakeZipPart *parts, size_t n_parts,
                            uint8_t **out_bytes, size_t *out_len) {
  uint8_t *zip = NULL;
  size_t zlen = 0, zcap = 0;
  uint8_t *cd = NULL;
  size_t cdlen = 0, cdcap = 0;

  for (size_t i = 0; i < n_parts; i++) {
    const char *name = parts[i].name;
    uint16_t fn_len = (uint16_t)strlen(name);
    const uint8_t *raw = parts[i].data;
    uint32_t raw_len = (uint32_t)parts[i].len;
    uint32_t crc = (uint32_t)crc32(0L, raw ? raw : (const Bytef *)"", raw_len);
    uint32_t lfh_off = (uint32_t)zlen;

    uint8_t lfh[30] = {0};
    wr32(lfh + 0, 0x04034B50u);
    wr16(lfh + 4, 20);
    wr16(lfh + 8, 0); /* STORE */
    wr32(lfh + 14, crc);
    wr32(lfh + 18, raw_len);
    wr32(lfh + 22, raw_len);
    wr16(lfh + 26, fn_len);
    append_bytes(&zip, &zlen, &zcap, lfh, sizeof(lfh));
    append_bytes(&zip, &zlen, &zcap, name, fn_len);
    append_bytes(&zip, &zlen, &zcap, raw, raw_len);

    uint8_t cdfh[46] = {0};
    wr32(cdfh + 0, 0x02014B50u);
    wr16(cdfh + 4, 20);
    wr16(cdfh + 6, 20);
    wr16(cdfh + 10, 0);
    wr32(cdfh + 16, crc);
    wr32(cdfh + 20, raw_len);
    wr32(cdfh + 24, raw_len);
    wr16(cdfh + 28, fn_len);
    wr32(cdfh + 42, lfh_off);
    append_bytes(&cd, &cdlen, &cdcap, cdfh, sizeof(cdfh));
    append_bytes(&cd, &cdlen, &cdcap, name, fn_len);
  }

  uint32_t cd_off = (uint32_t)zlen;
  append_bytes(&zip, &zlen, &zcap, cd, cdlen);

  uint8_t eocd[22] = {0};
  wr32(eocd + 0, 0x06054B50u);
  wr16(eocd + 8, (uint16_t)n_parts);
  wr16(eocd + 10, (uint16_t)n_parts);
  wr32(eocd + 12, (uint32_t)cdlen);
  wr32(eocd + 16, cd_off);
  append_bytes(&zip, &zlen, &zcap, eocd, sizeof(eocd));

  free(cd);
  *out_bytes = zip;
  *out_len = zlen;
  return true;
}

/* ---------------- Minimal DOCX XML parser & serializer ---------------- */

static void add_unsupported(FakeDoc *doc, const char *construct, uint64_t count,
                            const char *handling, const char *location) {
  for (size_t i = 0; i < doc->n_unsupported; i++) {
    if (strcmp(doc->unsupported[i].construct, construct) == 0) {
      doc->unsupported[i].count += count;
      return;
    }
  }
  FakeUnsupported *nu = realloc(doc->unsupported, (doc->n_unsupported + 1) * sizeof(FakeUnsupported));
  if (!nu) return;
  doc->unsupported = nu;
  doc->unsupported[doc->n_unsupported++] = (FakeUnsupported){
      .construct = xstrdup_n(construct, strlen(construct)),
      .count = count,
      .handling = xstrdup_n(handling, strlen(handling)),
      .location = xstrdup_n(location, strlen(location)),
  };
}

static size_t count_tag_occurrences(const char *xml, size_t len, const char *tag) {
  size_t cnt = 0;
  size_t tlen = strlen(tag);
  for (size_t i = 0; i + tlen + 1 < len; i++) {
    if (xml[i] == '<' && memcmp(xml + i + 1, tag, tlen) == 0) {
      char next = xml[i + 1 + tlen];
      if (next == '>' || next == ' ' || next == '/' || next == '\t' || next == '\n') {
        cnt++;
      }
    }
  }
  return cnt;
}

static void append_xml_decoded(StrBuf *dst, const char *src, size_t len) {
  for (size_t i = 0; i < len; i++) {
    if (src[i] == '&') {
      if (i + 5 <= len && memcmp(src + i, "&amp;", 5) == 0) {
        sb_append_n(dst, "&", 1); i += 4;
      } else if (i + 4 <= len && memcmp(src + i, "&lt;", 4) == 0) {
        sb_append_n(dst, "<", 1); i += 3;
      } else if (i + 4 <= len && memcmp(src + i, "&gt;", 4) == 0) {
        sb_append_n(dst, ">", 1); i += 3;
      } else if (i + 6 <= len && memcmp(src + i, "&quot;", 6) == 0) {
        sb_append_n(dst, "\"", 1); i += 5;
      } else if (i + 6 <= len && memcmp(src + i, "&apos;", 6) == 0) {
        sb_append_n(dst, "'", 1); i += 5;
      } else {
        sb_append_n(dst, "&", 1);
      }
    } else {
      sb_append_n(dst, &src[i], 1);
    }
  }
}

static bool tag_matches(const char *p, const char *end, const char *tag) {
  size_t tl = strlen(tag);
  if ((size_t)(end - p) < tl) return false;
  if (memcmp(p, tag, tl) != 0) return false;
  if (p + tl == end) return true;
  char c = p[tl];
  return c == ' ' || c == '>' || c == '/' || c == '\t' || c == '\r' || c == '\n';
}

static void parse_docx_xml(FakeDoc *doc, const char *xml, size_t len) {
  size_t tbl_cnt = count_tag_occurrences(xml, len, "w:tbl");
  size_t drw_cnt = count_tag_occurrences(xml, len, "w:drawing");
  size_t fld_cnt = count_tag_occurrences(xml, len, "w:fldSimple");
  if (tbl_cnt > 0) {
    add_unsupported(doc, "w:tbl", tbl_cnt, "not-rendered", "word/document.xml");
    doc->content_loss = true;
  }
  if (drw_cnt > 0) {
    add_unsupported(doc, "w:drawing", drw_cnt, "not-rendered", "word/document.xml");
    doc->content_loss = true;
  }
  if (fld_cnt > 0) {
    add_unsupported(doc, "w:fldSimple", fld_cnt, "not-rendered", "word/document.xml");
    doc->content_loss = true;
  }

  FakeSnapshot snap = {0};
  const char *cur = xml;
  const char *end = xml + len;

  while (cur < end) {
    const char *pstart = NULL;
    while (cur < end) {
      const char *lt = memchr(cur, '<', (size_t)(end - cur));
      if (!lt) { cur = end; break; }
      if (tag_matches(lt + 1, end, "w:p")) {
        const char *gt = memchr(lt, '>', (size_t)(end - lt));
        if (!gt) { cur = end; break; }
        pstart = gt + 1;
        /* Check self-closing <w:p/> */
        if (gt > lt && gt[-1] == '/') {
          FakePara *np = realloc(snap.paras, (snap.n_paras + 1) * sizeof(FakePara));
          snap.paras = np;
          snap.paras[snap.n_paras++] = (FakePara){.text = xstrdup_n("", 0), .len = 0, .fmt = NULL};
          cur = gt + 1;
          pstart = NULL;
          continue;
        }
        cur = pstart;
        break;
      }
      cur = lt + 1;
    }
    if (!pstart) break;

    /* Find matching </w:p> */
    const char *pend = NULL;
    const char *scan = pstart;
    while (scan < end) {
      const char *lt = memchr(scan, '<', (size_t)(end - scan));
      if (!lt) break;
      if (lt + 5 <= end && memcmp(lt, "</w:p>", 6) == 0) {
        pend = lt;
        cur = lt + 6;
        break;
      }
      scan = lt + 1;
    }
    if (!pend) {
      pend = end;
      cur = end;
    }

    StrBuf ptext = {0};
    uint8_t *pfmt = NULL;
    size_t pfmt_len = 0;

    /* Scan runs inside [pstart, pend) */
    const char *rc = pstart;
    uint8_t cur_fmt = 0;
    bool in_rpr = false;
    while (rc < pend) {
      const char *lt = memchr(rc, '<', (size_t)(pend - rc));
      if (!lt) break;
      const char *gt = memchr(lt, '>', (size_t)(pend - lt));
      if (!gt) break;

      if (tag_matches(lt + 1, pend, "w:r")) {
        cur_fmt = 0;
      } else if (tag_matches(lt + 1, pend, "w:rPr")) {
        in_rpr = !(gt > lt && gt[-1] == '/');
      } else if (lt + 7 <= pend && memcmp(lt, "</w:rPr>", 8) == 0) {
        in_rpr = false;
      } else if (in_rpr && tag_matches(lt + 1, pend, "w:b")) {
        if (!strstr(lt, "w:val=\"0\"") && !strstr(lt, "w:val=\"false\"")) cur_fmt |= NL_FORMAT_BOLD;
      } else if (in_rpr && tag_matches(lt + 1, pend, "w:i")) {
        if (!strstr(lt, "w:val=\"0\"") && !strstr(lt, "w:val=\"false\"")) cur_fmt |= NL_FORMAT_ITALIC;
      } else if (in_rpr && tag_matches(lt + 1, pend, "w:u")) {
        if (!strstr(lt, "w:val=\"none\"")) cur_fmt |= NL_FORMAT_UNDERLINE;
      } else if (tag_matches(lt + 1, pend, "w:t") && !(gt > lt && gt[-1] == '/')) {
        const char *tend = pend;
        const char *tscan = gt + 1;
        while (tscan < pend) {
          const char *tlt = memchr(tscan, '<', (size_t)(pend - tscan));
          if (!tlt) break;
          if (tlt + 6 <= pend && memcmp(tlt, "</w:t>", 6) == 0) {
            tend = tlt;
            break;
          }
          tscan = tlt + 1;
        }
        StrBuf chunk = {0};
        append_xml_decoded(&chunk, gt + 1, (size_t)(tend - (gt + 1)));
        if (chunk.len > 0) {
          sb_append_n(&ptext, chunk.data, chunk.len);
          uint8_t *nf = realloc(pfmt, pfmt_len + chunk.len);
          pfmt = nf;
          memset(pfmt + pfmt_len, cur_fmt, chunk.len);
          pfmt_len += chunk.len;
        }
        free(chunk.data);
        rc = (tend < pend) ? tend + 6 : pend;
        continue;
      } else if (tag_matches(lt + 1, pend, "w:tab")) {
        sb_append_n(&ptext, "\t", 1);
        uint8_t *nf = realloc(pfmt, pfmt_len + 1);
        pfmt = nf;
        pfmt[pfmt_len++] = cur_fmt;
      }
      rc = gt + 1;
    }

    FakePara *np = realloc(snap.paras, (snap.n_paras + 1) * sizeof(FakePara));
    snap.paras = np;
    snap.paras[snap.n_paras++] = (FakePara){
        .text = ptext.data ? ptext.data : xstrdup_n("", 0),
        .len = ptext.len,
        .fmt = pfmt,
    };
  }

  if (snap.n_paras == 0) {
    snap.n_paras = 1;
    snap.paras = calloc(1, sizeof(FakePara));
    snap.paras[0].text = xstrdup_n("", 0);
  }
  doc->cur = snap;
}

static char *serialize_document_xml(const FakeSnapshot *snap) {
  StrBuf sb = {0};
  sb_append(&sb,
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
            "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">\n"
            "  <w:body>\n");
  for (size_t pi = 0; pi < snap->n_paras; pi++) {
    const FakePara *para = &snap->paras[pi];
    sb_append(&sb, "    <w:p>");
    size_t i = 0;
    while (i < para->len) {
      uint8_t fmt = para->fmt[i];
      size_t j = i + 1;
      while (j < para->len && para->fmt[j] == fmt) j++;
      sb_append(&sb, "<w:r>");
      if (fmt != 0) {
        sb_append(&sb, "<w:rPr>");
        if (fmt & NL_FORMAT_BOLD) sb_append(&sb, "<w:b/>");
        if (fmt & NL_FORMAT_ITALIC) sb_append(&sb, "<w:i/>");
        if (fmt & NL_FORMAT_UNDERLINE) sb_append(&sb, "<w:u w:val=\"single\"/>");
        sb_append(&sb, "</w:rPr>");
      }
      sb_append(&sb, "<w:t xml:space=\"preserve\">");
      sb_append_xml_escaped(&sb, para->text + i, j - i);
      sb_append(&sb, "</w:t></w:r>");
      i = j;
    }
    sb_append(&sb, "</w:p>\n");
  }
  sb_append(&sb, "    <w:sectPr><w:pgSz w:w=\"12240\" w:h=\"15840\"/></w:sectPr>\n  </w:body>\n</w:document>\n");
  return sb.data;
}

/* ---------------- Bridge ABI implementation ---------------- */

uint32_t nl_abi_version(void) {
  return NL_ABI_VERSION;
}

int32_t nl_ctx_new(uint32_t client_major, uint32_t client_minor, uint64_t *out_ctx) {
  if (!out_ctx) return NL_E_INVALID_ARG;
  if (client_major != NL_ABI_MAJOR || client_minor > NL_ABI_MINOR) {
    return NL_E_VERSION;
  }
  FakeCtx *nc = realloc(g_ctxs, (g_n_ctxs + 1) * sizeof(FakeCtx));
  if (!nc) return NL_E_INTERNAL;
  g_ctxs = nc;
  FakeCtx *c = &g_ctxs[g_n_ctxs++];
  memset(c, 0, sizeof(*c));
  c->id = g_next_ctx_id++;
  c->next_id = 1;
  *out_ctx = c->id;
  return NL_OK;
}

int32_t nl_ctx_free(uint64_t ctx_id) {
  for (size_t i = 0; i < g_n_ctxs; i++) {
    if (g_ctxs[i].id == ctx_id) {
      FakeCtx *c = &g_ctxs[i];
      for (size_t bi = 0; bi < c->n_bufs; bi++) free(c->bufs[bi].buf.bytes);
      free(c->bufs);
      for (size_t di = 0; di < c->n_docs; di++) free_doc(c->docs[di].doc);
      free(c->docs);
      free(c->txns);
      free(c->last_error);
      g_ctxs[i] = g_ctxs[g_n_ctxs - 1];
      g_n_ctxs--;
      return NL_OK;
    }
  }
  return NL_E_INVALID_HANDLE;
}

int32_t nl_ctx_last_error(uint64_t ctx_id, uint64_t *out_buf) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  if (!out_buf) return NL_E_INVALID_ARG;
  return alloc_str_buf(ctx, ctx->last_error ? ctx->last_error : "", out_buf);
}

int32_t nl_buf_len(uint64_t ctx_id, uint64_t buf_id, uint64_t *out_len) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  if (!out_len) return NL_E_INVALID_ARG;
  for (size_t i = 0; i < ctx->n_bufs; i++) {
    if (ctx->bufs[i].id == buf_id) {
      *out_len = (uint64_t)ctx->bufs[i].buf.len;
      return NL_OK;
    }
  }
  set_ctx_err(ctx, "Invalid buffer handle");
  return NL_E_INVALID_HANDLE;
}

int32_t nl_buf_copy(uint64_t ctx_id, uint64_t buf_id, uint8_t *dst, size_t dst_len) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  for (size_t i = 0; i < ctx->n_bufs; i++) {
    if (ctx->bufs[i].id == buf_id) {
      size_t len = ctx->bufs[i].buf.len;
      if (dst_len < len) {
        set_ctx_err(ctx, "Destination buffer too small");
        return NL_E_RANGE;
      }
      if (len > 0) {
        if (!dst) return NL_E_INVALID_ARG;
        memcpy(dst, ctx->bufs[i].buf.bytes, len);
      }
      return NL_OK;
    }
  }
  set_ctx_err(ctx, "Invalid buffer handle");
  return NL_E_INVALID_HANDLE;
}

int32_t nl_buf_free(uint64_t ctx_id, uint64_t buf_id) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  for (size_t i = 0; i < ctx->n_bufs; i++) {
    if (ctx->bufs[i].id == buf_id) {
      free(ctx->bufs[i].buf.bytes);
      ctx->bufs[i] = ctx->bufs[ctx->n_bufs - 1];
      ctx->n_bufs--;
      return NL_OK;
    }
  }
  return NL_E_INVALID_HANDLE;
}

static int32_t register_doc(FakeCtx *ctx, FakeDoc *doc, uint64_t *out_doc) {
  FakeDocSlot *nd = realloc(ctx->docs, (ctx->n_docs + 1) * sizeof(FakeDocSlot));
  if (!nd) return NL_E_INTERNAL;
  ctx->docs = nd;
  uint64_t id = ctx->next_id++;
  ctx->docs[ctx->n_docs++] = (FakeDocSlot){.id = id, .doc = doc};
  *out_doc = id;
  return NL_OK;
}

int32_t nl_doc_new(uint64_t ctx_id, uint64_t *out_doc) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  if (!out_doc) return NL_E_INVALID_ARG;
  FakeDoc *doc = calloc(1, sizeof(FakeDoc));
  doc->cur.n_paras = 1;
  doc->cur.paras = calloc(1, sizeof(FakePara));
  doc->cur.paras[0].text = xstrdup_n("", 0);
  doc->format = xstrdup_n("docx", 4);
  doc->level = xstrdup_n("F1", 2);
  return register_doc(ctx, doc, out_doc);
}

int32_t nl_doc_open_docx(uint64_t ctx_id, const uint8_t *bytes, size_t len, uint64_t *out_doc) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  if (!bytes || len == 0 || !out_doc) {
    set_ctx_err(ctx, "Invalid DOCX buffer");
    return NL_E_INVALID_ARG;
  }

  FakeZipPart *parts = NULL;
  size_t n_parts = 0;
  if (!parse_zip_parts(bytes, len, &parts, &n_parts)) {
    set_ctx_err(ctx, "Corrupt or non-ZIP DOCX package");
    return NL_E_FORMAT;
  }

  const FakeZipPart *doc_xml = NULL;
  bool encrypted = false;
  for (size_t i = 0; i < n_parts; i++) {
    if (strcmp(parts[i].name, "word/document.xml") == 0) doc_xml = &parts[i];
    if (strcmp(parts[i].name, "EncryptedPackage") == 0) encrypted = true;
  }
  if (encrypted) {
    for (size_t i = 0; i < n_parts; i++) { free(parts[i].name); free(parts[i].data); }
    free(parts);
    set_ctx_err(ctx, "Encrypted DOCX package is unsupported in G1");
    return NL_E_UNSUPPORTED;
  }
  if (!doc_xml) {
    for (size_t i = 0; i < n_parts; i++) { free(parts[i].name); free(parts[i].data); }
    free(parts);
    set_ctx_err(ctx, "Missing word/document.xml in DOCX");
    return NL_E_FORMAT;
  }

  FakeDoc *doc = calloc(1, sizeof(FakeDoc));
  doc->format = xstrdup_n("docx", 4);
  doc->level = xstrdup_n("F1", 2);
  parse_docx_xml(doc, (const char *)doc_xml->data, doc_xml->len);

  doc->preserved_parts = calloc(n_parts, sizeof(FakeZipPart));
  for (size_t i = 0; i < n_parts; i++) {
    if (strcmp(parts[i].name, "word/document.xml") == 0) {
      free(parts[i].name);
      free(parts[i].data);
      continue;
    }
    doc->preserved_parts[doc->n_preserved_parts++] = parts[i];
    if (strncmp(parts[i].name, "word/header", 11) == 0 ||
        strncmp(parts[i].name, "word/footer", 11) == 0) {
      add_unsupported(doc, "header/footer", 1, "preserved-verbatim", parts[i].name);
    }
  }
  free(parts);
  return register_doc(ctx, doc, out_doc);
}

int32_t nl_doc_save_docx(uint64_t ctx_id, uint64_t doc_id, uint64_t *out_buf) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) {
    set_ctx_err(ctx, "Invalid document handle");
    return NL_E_INVALID_HANDLE;
  }
  if (!out_buf) return NL_E_INVALID_ARG;

  char *xml = serialize_document_xml(&doc->cur);
  size_t xml_len = strlen(xml);

  size_t total_parts = doc->n_preserved_parts > 0 ? doc->n_preserved_parts + 1 : 4;
  FakeZipPart *parts = calloc(total_parts, sizeof(FakeZipPart));
  size_t idx = 0;

  if (doc->n_preserved_parts > 0) {
    for (size_t i = 0; i < doc->n_preserved_parts; i++) {
      parts[idx++] = doc->preserved_parts[i];
    }
    parts[idx++] = (FakeZipPart){
        .name = "word/document.xml",
        .data = (uint8_t *)xml,
        .len = xml_len,
    };
  } else {
    static const char *ct =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
        "  <Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
        "  <Default Extension=\"xml\" ContentType=\"application/xml\"/>\n"
        "  <Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>\n"
        "</Types>\n";
    static const char *rels =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
        "  <Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>\n"
        "</Relationships>\n";
    static const char *drels =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"/>\n";
    parts[idx++] = (FakeZipPart){.name = "[Content_Types].xml", .data = (uint8_t *)ct, .len = strlen(ct)};
    parts[idx++] = (FakeZipPart){.name = "_rels/.rels", .data = (uint8_t *)rels, .len = strlen(rels)};
    parts[idx++] = (FakeZipPart){.name = "word/_rels/document.xml.rels", .data = (uint8_t *)drels, .len = strlen(drels)};
    parts[idx++] = (FakeZipPart){.name = "word/document.xml", .data = (uint8_t *)xml, .len = xml_len};
  }

  uint8_t *zip_bytes = NULL;
  size_t zip_len = 0;
  write_zip_parts(parts, idx, &zip_bytes, &zip_len);
  free(parts);
  free(xml);

  int32_t rc = alloc_buf(ctx, zip_bytes, zip_len, out_buf);
  free(zip_bytes);
  if (rc == NL_OK) {
    doc->has_saved_once = true;
    doc->saved_gen = doc->edit_gen;
  }
  /* v1.1/v1.2: nl_doc_save_docx does NOT clear dirty; caller calls nl_doc_mark_saved after durable write. */
  return rc;
}

int32_t nl_doc_mark_saved(uint64_t ctx_id, uint64_t doc_id) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (doc->in_txn) return NL_E_TXN_STATE;
  if (!doc->has_saved_once) return NL_E_INVALID_ARG;
  if (doc->saved_gen == doc->edit_gen) {
    doc->dirty = false;
  }
  return NL_OK;
}

int32_t nl_doc_close(uint64_t ctx_id, uint64_t doc_id) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  for (size_t i = 0; i < ctx->n_docs; i++) {
    if (ctx->docs[i].id == doc_id) {
      free_doc(ctx->docs[i].doc);
      ctx->docs[i] = ctx->docs[ctx->n_docs - 1];
      ctx->n_docs--;
      return NL_OK;
    }
  }
  return NL_E_INVALID_HANDLE;
}

int32_t nl_doc_paragraph_count(uint64_t ctx_id, uint64_t doc_id, uint64_t *out_n) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_n) return NL_E_INVALID_ARG;
  *out_n = (uint64_t)doc->cur.n_paras;
  return NL_OK;
}

int32_t nl_doc_paragraph_text(uint64_t ctx_id, uint64_t doc_id, uint64_t para, uint64_t *out_buf) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_buf) return NL_E_INVALID_ARG;
  if (para >= doc->cur.n_paras) {
    set_ctx_err(ctx, "Paragraph index out of range");
    return NL_E_RANGE;
  }
  return alloc_buf(ctx, (const uint8_t *)doc->cur.paras[para].text, doc->cur.paras[para].len, out_buf);
}

int32_t nl_doc_fidelity_report(uint64_t ctx_id, uint64_t doc_id, uint64_t *out_buf) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_buf) return NL_E_INVALID_ARG;

  StrBuf sb = {0};
  sb_append(&sb, "{\"format\":");
  sb_append_json_str(&sb, doc->format, strlen(doc->format));
  sb_append(&sb, ",\"level\":");
  sb_append_json_str(&sb, doc->level, strlen(doc->level));
  sb_append(&sb, ",\"preserved_parts\":[");
  for (size_t i = 0; i < doc->n_preserved_parts; i++) {
    if (i > 0) sb_append(&sb, ",");
    sb_append_json_str(&sb, doc->preserved_parts[i].name, strlen(doc->preserved_parts[i].name));
  }
  sb_append(&sb, "],\"unsupported\":[");
  for (size_t i = 0; i < doc->n_unsupported; i++) {
    if (i > 0) sb_append(&sb, ",");
    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%llu", (unsigned long long)doc->unsupported[i].count);
    sb_append(&sb, "{\"construct\":");
    sb_append_json_str(&sb, doc->unsupported[i].construct, strlen(doc->unsupported[i].construct));
    sb_append(&sb, ",\"count\":");
    sb_append(&sb, cnt);
    sb_append(&sb, ",\"handling\":");
    sb_append_json_str(&sb, doc->unsupported[i].handling, strlen(doc->unsupported[i].handling));
    sb_append(&sb, ",\"location\":");
    sb_append_json_str(&sb, doc->unsupported[i].location, strlen(doc->unsupported[i].location));
    sb_append(&sb, "}");
  }
  sb_append(&sb, "],\"content_loss\":");
  sb_append(&sb, doc->content_loss ? "true" : "false");
  sb_append(&sb, "}");

  int32_t rc = alloc_str_buf(ctx, sb.data, out_buf);
  free(sb.data);
  return rc;
}

int32_t nl_doc_is_dirty(uint64_t ctx_id, uint64_t doc_id, uint32_t *out_dirty) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_dirty) return NL_E_INVALID_ARG;
  *out_dirty = doc->dirty ? 1u : 0u;
  return NL_OK;
}

int32_t nl_txn_begin(uint64_t ctx_id, uint64_t doc_id, uint64_t *out_txn) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_txn) return NL_E_INVALID_ARG;
  if (doc->in_txn) {
    set_ctx_err(ctx, "Transaction already open on document");
    return NL_E_TXN_STATE;
  }
  FakeTxnSlot *nt = realloc(ctx->txns, (ctx->n_txns + 1) * sizeof(FakeTxnSlot));
  if (!nt) return NL_E_INTERNAL;
  ctx->txns = nt;
  uint64_t tid = ctx->next_id++;
  ctx->txns[ctx->n_txns++] = (FakeTxnSlot){.id = tid, .doc_id = doc_id};
  doc->in_txn = true;
  doc->active_txn_id = tid;
  doc->txn_pre_snapshot = clone_snapshot(&doc->cur);
  *out_txn = tid;
  return NL_OK;
}

static FakeDoc *resolve_open_txn(FakeCtx *ctx, uint64_t txn_id) {
  FakeTxnSlot *slot = find_txn(ctx, txn_id);
  if (!slot) {
    set_ctx_err(ctx, "Invalid or closed transaction handle");
    return NULL;
  }
  FakeDoc *doc = find_doc(ctx, slot->doc_id);
  if (!doc || !doc->in_txn || doc->active_txn_id != txn_id) {
    set_ctx_err(ctx, "Transaction is not active");
    return NULL;
  }
  return doc;
}

int32_t nl_txn_insert_text(uint64_t ctx_id, uint64_t txn_id, uint64_t para_idx,
                           uint64_t byte_offset, const uint8_t *text, size_t len) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = resolve_open_txn(ctx, txn_id);
  if (!doc) return NL_E_TXN_STATE;
  if (!text && len > 0) return NL_E_INVALID_ARG;
  if (!valid_utf8(text, len)) {
    set_ctx_err(ctx, "Invalid UTF-8 text");
    return NL_E_UTF8;
  }
  if (para_idx >= doc->cur.n_paras) {
    set_ctx_err(ctx, "Paragraph out of range");
    return NL_E_RANGE;
  }
  FakePara *p = &doc->cur.paras[para_idx];
  if (!is_utf8_boundary(p->text, p->len, (size_t)byte_offset)) {
    set_ctx_err(ctx, "Offset is not a UTF-8 boundary");
    return NL_E_RANGE;
  }
  if (len == 0) return NL_OK;

  /* Split on '\n' if present */
  const uint8_t *nl = memchr(text, '\n', len);
  if (!nl) {
    size_t nlen = p->len + len;
    char *nt = malloc(nlen + 1);
    uint8_t *nf = malloc(nlen > 0 ? nlen : 1);
    memcpy(nt, p->text, (size_t)byte_offset);
    memcpy(nt + byte_offset, text, len);
    memcpy(nt + byte_offset + len, p->text + byte_offset, p->len - (size_t)byte_offset);
    nt[nlen] = '\0';

    if (byte_offset > 0) memcpy(nf, p->fmt, (size_t)byte_offset);
    uint8_t inherit_fmt = (byte_offset > 0) ? p->fmt[byte_offset - 1]
                                            : (p->len > 0 ? p->fmt[0] : 0);
    memset(nf + byte_offset, inherit_fmt, len);
    if (p->len > byte_offset) {
      memcpy(nf + byte_offset + len, p->fmt + byte_offset, p->len - (size_t)byte_offset);
    }

    free(p->text);
    free(p->fmt);
    p->text = nt;
    p->fmt = nf;
    p->len = nlen;
    return NL_OK;
  }

  /* Recursive/iterative split on '\n' */
  size_t cur_para = (size_t)para_idx;
  size_t cur_off = (size_t)byte_offset;
  size_t pos = 0;
  while (pos <= len) {
    const uint8_t *next_nl = (pos < len) ? memchr(text + pos, '\n', len - pos) : NULL;
    size_t seg_len = next_nl ? (size_t)(next_nl - (text + pos)) : (len - pos);
    if (seg_len > 0) {
      int32_t rc = nl_txn_insert_text(ctx_id, txn_id, cur_para, cur_off, text + pos, seg_len);
      if (rc != NL_OK) return rc;
      cur_off += seg_len;
    }
    if (!next_nl) break;

    /* Split paragraph cur_para at cur_off */
    FakePara *cp = &doc->cur.paras[cur_para];
    size_t tail_len = cp->len - cur_off;
    FakePara right = {
        .text = xstrdup_n(cp->text + cur_off, tail_len),
        .len = tail_len,
        .fmt = tail_len > 0 ? malloc(tail_len) : NULL,
    };
    if (tail_len > 0) memcpy(right.fmt, cp->fmt + cur_off, tail_len);
    cp->len = cur_off;
    cp->text[cur_off] = '\0';

    FakePara *narr = realloc(doc->cur.paras, (doc->cur.n_paras + 1) * sizeof(FakePara));
    doc->cur.paras = narr;
    memmove(&doc->cur.paras[cur_para + 2], &doc->cur.paras[cur_para + 1],
            (doc->cur.n_paras - (cur_para + 1)) * sizeof(FakePara));
    doc->cur.paras[cur_para + 1] = right;
    doc->cur.n_paras++;
    cur_para++;
    cur_off = 0;
    pos += seg_len + 1;
  }
  return NL_OK;
}

int32_t nl_txn_delete_text(uint64_t ctx_id, uint64_t txn_id, uint64_t para_idx,
                           uint64_t byte_offset, uint64_t byte_len) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = resolve_open_txn(ctx, txn_id);
  if (!doc) return NL_E_TXN_STATE;
  if (para_idx >= doc->cur.n_paras) return NL_E_RANGE;
  FakePara *p = &doc->cur.paras[para_idx];
  if (!is_utf8_boundary(p->text, p->len, (size_t)byte_offset)) return NL_E_RANGE;
  if (byte_len == 0) return NL_OK;

  if (byte_offset + byte_len <= p->len) {
    if (!is_utf8_boundary(p->text, p->len, (size_t)(byte_offset + byte_len))) return NL_E_RANGE;
    size_t rem = p->len - (size_t)(byte_offset + byte_len);
    memmove(p->text + byte_offset, p->text + byte_offset + byte_len, rem + 1);
    if (rem > 0) memmove(p->fmt + byte_offset, p->fmt + byte_offset + byte_len, rem);
    p->len -= (size_t)byte_len;
    return NL_OK;
  }

  /* Deleting past paragraph end spans paragraphs (1 byte per break) and joins with target */
  uint64_t rem = byte_len - (uint64_t)(p->len - (size_t)byte_offset);
  size_t cur = (size_t)para_idx;
  while (rem > 0 && cur + 1 < doc->cur.n_paras) {
    rem--; /* consume 1 byte for the paragraph break */
    FakePara *next = &doc->cur.paras[cur + 1];
    if (rem >= (uint64_t)next->len && cur + 2 < doc->cur.n_paras && rem > (uint64_t)next->len) {
      rem -= (uint64_t)next->len;
      free(next->text);
      free(next->fmt);
      memmove(&doc->cur.paras[cur + 1], &doc->cur.paras[cur + 2],
              (doc->cur.n_paras - (cur + 2)) * sizeof(FakePara));
      doc->cur.n_paras--;
      continue;
    }
    size_t del_in_next = (rem <= (uint64_t)next->len) ? (size_t)rem : next->len;
    size_t tail_len = next->len - del_in_next;
    size_t nlen = (size_t)byte_offset + tail_len;
    char *nt = malloc(nlen + 1);
    uint8_t *nf = malloc(nlen > 0 ? nlen : 1);
    if (byte_offset > 0) {
      memcpy(nt, p->text, (size_t)byte_offset);
      memcpy(nf, p->fmt, (size_t)byte_offset);
    }
    if (tail_len > 0) {
      memcpy(nt + byte_offset, next->text + del_in_next, tail_len);
      memcpy(nf + byte_offset, next->fmt + del_in_next, tail_len);
    }
    nt[nlen] = '\0';
    free(p->text);
    free(p->fmt);
    p->text = nt;
    p->fmt = nf;
    p->len = nlen;
    free(next->text);
    free(next->fmt);
    memmove(&doc->cur.paras[cur + 1], &doc->cur.paras[cur + 2],
            (doc->cur.n_paras - (cur + 2)) * sizeof(FakePara));
    doc->cur.n_paras--;
    rem = 0;
  }
  if (rem > 0) {
    /* Truncate remaining tail on final paragraph */
    p->len = (size_t)byte_offset;
    p->text[byte_offset] = '\0';
  }
  return NL_OK;
}

int32_t nl_txn_set_format(uint64_t ctx_id, uint64_t txn_id, uint64_t para_idx,
                          uint64_t byte_offset, uint64_t byte_len, uint32_t mask, uint32_t values) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = resolve_open_txn(ctx, txn_id);
  if (!doc) return NL_E_TXN_STATE;
  if (para_idx >= doc->cur.n_paras) return NL_E_RANGE;
  FakePara *p = &doc->cur.paras[para_idx];
  if (byte_offset + byte_len > p->len) return NL_E_RANGE;
  for (size_t i = (size_t)byte_offset; i < (size_t)(byte_offset + byte_len); i++) {
    p->fmt[i] = (uint8_t)((p->fmt[i] & ~mask) | (values & mask));
  }
  return NL_OK;
}

static void remove_txn_slot(FakeCtx *ctx, uint64_t txn_id) {
  for (size_t i = 0; i < ctx->n_txns; i++) {
    if (ctx->txns[i].id == txn_id) {
      ctx->txns[i] = ctx->txns[ctx->n_txns - 1];
      ctx->n_txns--;
      return;
    }
  }
}

int32_t nl_txn_commit(uint64_t ctx_id, uint64_t txn_id) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = resolve_open_txn(ctx, txn_id);
  if (!doc) return NL_E_TXN_STATE;

  if (doc->n_undo == NL_FAKE_MAX_UNDO) {
    free_snapshot(&doc->undo_stack[0]);
    memmove(&doc->undo_stack[0], &doc->undo_stack[1], (NL_FAKE_MAX_UNDO - 1) * sizeof(FakeSnapshot));
    doc->n_undo--;
  }
  doc->undo_stack[doc->n_undo++] = doc->txn_pre_snapshot;
  memset(&doc->txn_pre_snapshot, 0, sizeof(doc->txn_pre_snapshot));

  for (size_t i = 0; i < doc->n_redo; i++) free_snapshot(&doc->redo_stack[i]);
  doc->n_redo = 0;

  doc->dirty = true;
  doc->edit_gen++;
  doc->layout_rev++;
  doc->in_txn = false;
  doc->active_txn_id = 0;
  remove_txn_slot(ctx, txn_id);
  return NL_OK;
}

int32_t nl_txn_abort(uint64_t ctx_id, uint64_t txn_id) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = resolve_open_txn(ctx, txn_id);
  if (!doc) return NL_E_TXN_STATE;

  free_snapshot(&doc->cur);
  doc->cur = doc->txn_pre_snapshot;
  memset(&doc->txn_pre_snapshot, 0, sizeof(doc->txn_pre_snapshot));
  doc->in_txn = false;
  doc->active_txn_id = 0;
  remove_txn_slot(ctx, txn_id);
  return NL_OK;
}

int32_t nl_doc_undo(uint64_t ctx_id, uint64_t doc_id, uint32_t *out_did) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_did) return NL_E_INVALID_ARG;
  if (doc->n_undo == 0) {
    *out_did = 0;
    return NL_OK;
  }
  if (doc->n_redo < NL_FAKE_MAX_UNDO) {
    doc->redo_stack[doc->n_redo++] = doc->cur;
  } else {
    free_snapshot(&doc->cur);
  }
  doc->cur = doc->undo_stack[--doc->n_undo];
  doc->dirty = true;
  doc->edit_gen++;
  doc->layout_rev++;
  *out_did = 1;
  return NL_OK;
}

int32_t nl_doc_redo(uint64_t ctx_id, uint64_t doc_id, uint32_t *out_did) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_did) return NL_E_INVALID_ARG;
  if (doc->n_redo == 0) {
    *out_did = 0;
    return NL_OK;
  }
  if (doc->n_undo < NL_FAKE_MAX_UNDO) {
    doc->undo_stack[doc->n_undo++] = doc->cur;
  } else {
    free_snapshot(&doc->cur);
  }
  doc->cur = doc->redo_stack[--doc->n_redo];
  doc->dirty = true;
  doc->edit_gen++;
  doc->layout_rev++;
  *out_did = 1;
  return NL_OK;
}

static int32_t fake_carlito_char_advance_mpt(uint32_t cp, bool bold) {
  static const int32_t carlito_reg[95] = {
      3000,3000,3750,6000,6000,9750,7500,2250,3750,3750,4500,6750,3000,3750,3000,3000,
      6000,6000,6000,6000,6000,6000,6000,6000,6000,6000,3000,3000,6750,6750,6750,6000,
      11250,7500,7500,8250,8250,7500,6750,8250,8250,3000,5250,7500,6000,9000,8250,8250,
      7500,8250,8250,7500,6750,8250,7500,10500,7500,7500,6750,3000,3000,3000,5250,6000,
      3750,6000,6000,5250,6000,6000,3000,6000,6000,2250,2250,5250,2250,9000,6000,6000,
      6000,6000,3750,5250,3000,6000,5250,8250,5250,5250,5250,3750,3000,3750,6750};
  static const int32_t carlito_bold[95] = {
      3000,3750,5250,6000,6000,9750,8250,2250,3750,3750,4500,6750,3000,3750,3000,3000,
      6000,6000,6000,6000,6000,6000,6000,6000,6000,6000,3750,3750,6750,6750,6750,6750,
      10500,8250,8250,8250,8250,7500,6750,8250,8250,3000,6000,8250,6750,9000,8250,8250,
      7500,8250,8250,7500,6750,8250,7500,10500,7500,7500,6750,3750,3000,3750,6750,6000,
      3750,6000,6750,6000,6750,6000,3750,6750,6750,3000,3000,6000,3000,9750,6750,6750,
      6750,6750,4500,6000,3750,6750,6000,8250,6000,6000,5250,4500,3000,4500,6750};
  if (cp >= 32 && cp <= 126) {
    return bold ? carlito_bold[cp - 32] : carlito_reg[cp - 32];
  }
  if (cp == '\t') return 24000;
  return bold ? 6350 : 6000;
}

static size_t utf8_decode_one(const char *s, size_t rem, uint32_t *out_cp) {
  uint8_t c = (uint8_t)s[0];
  if (c < 0x80 || rem == 1) { *out_cp = c; return 1; }
  if ((c & 0xE0) == 0xC0 && rem >= 2) {
    *out_cp = ((uint32_t)(c & 0x1F) << 6) | (uint32_t)((uint8_t)s[1] & 0x3F);
    return 2;
  }
  if ((c & 0xF0) == 0xE0 && rem >= 3) {
    *out_cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)((uint8_t)s[1] & 0x3F) << 6) |
              (uint32_t)((uint8_t)s[2] & 0x3F);
    return 3;
  }
  if ((c & 0xF8) == 0xF0 && rem >= 4) {
    *out_cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)((uint8_t)s[1] & 0x3F) << 12) |
              ((uint32_t)((uint8_t)s[2] & 0x3F) << 6) | (uint32_t)((uint8_t)s[3] & 0x3F);
    return 4;
  }
  *out_cp = c;
  return 1;
}

static bool is_combining_or_extend(uint32_t cp) {
  return (cp >= 0x0300 && cp <= 0x036F) ||
         (cp >= 0x1AB0 && cp <= 0x1AFF) ||
         (cp >= 0x1DC0 && cp <= 0x1DFF) ||
         (cp >= 0x20D0 && cp <= 0x20FF) ||
         (cp >= 0xFE00 && cp <= 0xFE0F) ||
         (cp >= 0xFE20 && cp <= 0xFE2F) ||
         cp == 0x200D; /* ZWJ */
}

static size_t prev_scalar_off(const char *s, size_t off) {
  if (off == 0) return 0;
  size_t p = off - 1;
  while (p > 0 && (((uint8_t)s[p]) & 0xC0u) == 0x80u) p--;
  return p;
}

static void find_cluster_bounds(const char *s, size_t len, size_t off, size_t *out_start, size_t *out_end) {
  if (len == 0) { *out_start = 0; *out_end = 0; return; }
  /* Walk backward to start of cluster containing/preceding off */
  size_t cur = off;
  if (cur > len) cur = len;
  /* Compute all cluster boundaries left-to-right for exact consistency on mid-cluster offsets */
  size_t c_start = 0;
  size_t pos = 0;
  while (pos < len) {
    uint32_t cp = 0;
    size_t clen = utf8_decode_one(s + pos, len - pos, &cp);
    size_t c_end = pos + clen;
    while (c_end < len) {
      uint32_t ncp = 0;
      size_t nlen = utf8_decode_one(s + c_end, len - c_end, &ncp);
      if (ncp == 0x200D) {
        c_end += nlen;
        if (c_end < len) {
          uint32_t joined = 0;
          c_end += utf8_decode_one(s + c_end, len - c_end, &joined);
        }
        continue;
      }
      if (is_combining_or_extend(ncp)) {
        c_end += nlen;
        continue;
      }
      break;
    }
    if (off >= c_start && off < c_end) {
      *out_start = c_start;
      *out_end = c_end;
      return;
    }
    c_start = c_end;
    pos = c_end;
  }
  *out_start = len;
  *out_end = len;
}

static int fake_word_class(uint32_t cp) {
  if (cp == ' ' || cp == '\t' || cp == '\x0b' || cp == 0xA0u) return 0; /* whitespace */
  if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
      (cp >= '0' && cp <= '9') || cp == '_' || cp >= 0xC0u) {
    return 1; /* word */
  }
  return 2; /* punctuation / symbol */
}

int32_t nl_doc_boundary(uint64_t ctx_id, uint64_t doc_id, uint64_t para_idx, uint64_t byte_offset,
                        uint32_t kind, uint32_t dir, uint64_t *out_byte_offset) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_byte_offset) return NL_E_INVALID_ARG;
  if (para_idx >= doc->cur.n_paras) return NL_E_RANGE;
  const FakePara *p = &doc->cur.paras[para_idx];
  if (!is_utf8_boundary(p->text, p->len, (size_t)byte_offset)) return NL_E_RANGE;
  if (kind != NL_BOUNDARY_GRAPHEME && kind != NL_BOUNDARY_WORD &&
      kind != NL_BOUNDARY_WORD_START && kind != NL_BOUNDARY_WORD_END) {
    return NL_E_INVALID_ARG;
  }
  if (dir != NL_DIR_PREV && dir != NL_DIR_NEXT) return NL_E_INVALID_ARG;

  size_t off = (size_t)byte_offset;
  if (kind == NL_BOUNDARY_WORD_START || kind == NL_BOUNDARY_WORD_END) {
    bool want_start = (kind == NL_BOUNDARY_WORD_START);
    if (dir == NL_DIR_PREV) {
      if (off == 0) { *out_byte_offset = 0; return NL_OK; }
      size_t i = off;
      while (i > 0) {
        size_t pp = prev_scalar_off(p->text, i);
        uint32_t cp = 0;
        utf8_decode_one(p->text + pp, i - pp, &cp);
        int cls = fake_word_class(cp);
        size_t seg_s = pp;
        while (seg_s > 0) {
          size_t sp = prev_scalar_off(p->text, seg_s);
          uint32_t scp = 0;
          utf8_decode_one(p->text + sp, seg_s - sp, &scp);
          if (fake_word_class(scp) != cls) break;
          seg_s = sp;
        }
        size_t seg_e = i;
        while (seg_e < p->len) {
          uint32_t ecp = 0;
          size_t stp = utf8_decode_one(p->text + seg_e, p->len - seg_e, &ecp);
          if (fake_word_class(ecp) != cls) break;
          seg_e += stp;
        }
        if (cls == 1) {
          size_t cand = want_start ? seg_s : seg_e;
          if (cand < off) { *out_byte_offset = (uint64_t)cand; return NL_OK; }
        }
        i = seg_s;
      }
      *out_byte_offset = 0;
      return NL_OK;
    } else {
      if (off >= p->len) { *out_byte_offset = (uint64_t)p->len; return NL_OK; }
      size_t i = off;
      while (i < p->len) {
        uint32_t cp = 0;
        size_t step0 = utf8_decode_one(p->text + i, p->len - i, &cp);
        int cls = fake_word_class(cp);
        size_t seg_s = i;
        while (seg_s > 0) {
          size_t sp = prev_scalar_off(p->text, seg_s);
          uint32_t scp = 0;
          utf8_decode_one(p->text + sp, seg_s - sp, &scp);
          if (fake_word_class(scp) != cls) break;
          seg_s = sp;
        }
        size_t seg_e = i + step0;
        while (seg_e < p->len) {
          uint32_t ecp = 0;
          size_t stp = utf8_decode_one(p->text + seg_e, p->len - seg_e, &ecp);
          if (fake_word_class(ecp) != cls) break;
          seg_e += stp;
        }
        if (cls == 1) {
          size_t cand = want_start ? seg_s : seg_e;
          if (cand > off) { *out_byte_offset = (uint64_t)cand; return NL_OK; }
        }
        i = seg_e;
      }
      *out_byte_offset = (uint64_t)p->len;
      return NL_OK;
    }
  }
  if (kind == NL_BOUNDARY_GRAPHEME) {
    if (dir == NL_DIR_PREV) {
      if (off == 0) { *out_byte_offset = 0; return NL_OK; }
      size_t cs = 0, ce = 0;
      find_cluster_bounds(p->text, p->len, off, &cs, &ce);
      if (off > cs && off < ce) {
        /* Mid-cluster scalar boundary: PREV returns cluster start */
        *out_byte_offset = (uint64_t)cs;
      } else {
        size_t prev = prev_scalar_off(p->text, off);
        find_cluster_bounds(p->text, p->len, prev, &cs, &ce);
        *out_byte_offset = (uint64_t)cs;
      }
    } else {
      if (off >= p->len) { *out_byte_offset = (uint64_t)p->len; return NL_OK; }
      size_t cs = 0, ce = 0;
      find_cluster_bounds(p->text, p->len, off, &cs, &ce);
      *out_byte_offset = (uint64_t)ce;
    }
    return NL_OK;
  }

  /* NL_BOUNDARY_WORD: stops at both sides of spaces and punctuation */
  if (dir == NL_DIR_PREV) {
    if (off == 0) { *out_byte_offset = 0; return NL_OK; }
    size_t prev = prev_scalar_off(p->text, off);
    uint32_t cp0 = 0;
    utf8_decode_one(p->text + prev, off - prev, &cp0);
    int cls = fake_word_class(cp0);
    size_t i = prev;
    while (i > 0) {
      size_t pp = prev_scalar_off(p->text, i);
      uint32_t cp = 0;
      utf8_decode_one(p->text + pp, i - pp, &cp);
      if (fake_word_class(cp) != cls) break;
      i = pp;
    }
    *out_byte_offset = (uint64_t)i;
  } else {
    if (off >= p->len) { *out_byte_offset = (uint64_t)p->len; return NL_OK; }
    uint32_t cp0 = 0;
    size_t step0 = utf8_decode_one(p->text + off, p->len - off, &cp0);
    int cls = fake_word_class(cp0);
    size_t i = off + step0;
    while (i < p->len) {
      uint32_t cp = 0;
      size_t step = utf8_decode_one(p->text + i, p->len - i, &cp);
      if (fake_word_class(cp) != cls) break;
      i += step;
    }
    *out_byte_offset = (uint64_t)i;
  }
  return NL_OK;
}

static int32_t fake_layout_impl(FakeCtx *ctx, FakeDoc *doc, uint32_t width_milli_pt,
                                bool use_range, uint64_t y_from, uint64_t y_to,
                                uint64_t *out_buf) {
  if (use_range && y_from > y_to) return NL_E_INVALID_ARG;

  const int32_t page_w = (width_milli_pt >= 36000) ? (int32_t)width_milli_pt : 612000;
  const int32_t page_h = 792000;
  const int32_t margin = (page_w / 8 < 72000) ? (page_w / 8) : 72000;
  const int32_t content_w = page_w - 2 * margin;
  const int32_t line_h = 16500;
  const int32_t baseline_off = 12500;

  StrBuf lines_sb = {0};
  StrBuf blocks_sb = {0};
  char num[512];
  int32_t y = margin;
  bool first_line = true;
  bool first_block = true;

  for (size_t pi = 0; pi < doc->cur.n_paras; pi++) {
    const FakePara *p = &doc->cur.paras[pi];
    if (p->len == 0) {
      bool vis = !use_range || ((uint64_t)(y + line_h) > y_from && (uint64_t)y < y_to);
      if (vis) {
        if (!first_line) sb_append(&lines_sb, ",");
        first_line = false;
        snprintf(num, sizeof(num),
                 "{\"para\":%zu,\"y\":%d,\"baseline\":%d,\"h\":%d,\"soft_break_after\":false,\"runs\":[{\"x\":%d,\"w\":0,\"text\":\"\",\"byte_start\":0,\"font\":\"Carlito\",\"size\":11000,\"b\":0,\"i\":0,\"u\":0,\"advances\":[]}]}",
                 pi, y, y + baseline_off, line_h, margin);
        sb_append(&lines_sb, num);
      }
      y += line_h + 4000;
      continue;
    }

    size_t line_start = 0;
    while (line_start < p->len) {
      int32_t cur_w = 0;
      size_t pos = line_start;
      size_t last_space_end = 0;
      bool soft_break = false;
      while (pos < p->len) {
        uint32_t cp = 0;
        size_t clen = utf8_decode_one(p->text + pos, p->len - pos, &cp);
        if (cp == 0x0B) {
          pos += clen;
          soft_break = true;
          break;
        }
        int32_t cadv = fake_carlito_char_advance_mpt(cp, (p->fmt[pos] & NL_FORMAT_BOLD) != 0);
        if (pos > line_start && cur_w + cadv > content_w) {
          if (last_space_end > line_start) pos = last_space_end;
          break;
        }
        cur_w += cadv;
        pos += clen;
        if (cp == ' ') last_space_end = pos;
      }
      if (pos == line_start) {
        uint32_t cp = 0;
        pos += utf8_decode_one(p->text + pos, p->len - pos, &cp);
      }
      size_t line_end = pos;

      bool vis = !use_range || ((uint64_t)(y + line_h) > y_from && (uint64_t)y < y_to);
      if (vis) {
        if (!first_line) sb_append(&lines_sb, ",");
        first_line = false;
        snprintf(num, sizeof(num),
                 "{\"para\":%zu,\"y\":%d,\"baseline\":%d,\"h\":%d,\"soft_break_after\":%s,\"runs\":[",
                 pi, y, y + baseline_off, line_h, soft_break ? "true" : "false");
        sb_append(&lines_sb, num);

        int32_t run_x = margin;
        size_t ri = line_start;
        bool first_run = true;
        while (ri < line_end) {
          uint8_t fmt = p->fmt[ri];
          size_t rj = ri + 1;
          while (rj < line_end && p->fmt[rj] == fmt) rj++;
          while (rj < line_end && !is_utf8_boundary(p->text, p->len, rj)) rj++;

          if (!first_run) sb_append(&lines_sb, ",");
          first_run = false;

          int32_t run_w = 0;
          StrBuf adv_sb = {0};
          sb_append(&adv_sb, "[");
          bool first_adv = true;
          size_t cp_pos = ri;
          while (cp_pos < rj) {
            uint32_t cp = 0;
            size_t clen = utf8_decode_one(p->text + cp_pos, rj - cp_pos, &cp);
            int32_t cadv = (cp < 0x20) ? 0 : fake_carlito_char_advance_mpt(cp, (fmt & NL_FORMAT_BOLD) != 0);
            run_w += cadv;
            if (!first_adv) sb_append(&adv_sb, ",");
            first_adv = false;
            snprintf(num, sizeof(num), "%d", cadv);
            sb_append(&adv_sb, num);
            cp_pos += clen;
          }
          sb_append(&adv_sb, "]");

          snprintf(num, sizeof(num), "{\"x\":%d,\"w\":%d,\"text\":", run_x, run_w);
          sb_append(&lines_sb, num);
          sb_append_json_str(&lines_sb, p->text + ri, rj - ri);
          snprintf(num, sizeof(num),
                   ",\"byte_start\":%zu,\"font\":\"Carlito\",\"size\":11000,\"b\":%d,\"i\":%d,\"u\":%d,\"advances\":",
                   ri, (fmt & NL_FORMAT_BOLD) ? 1 : 0, (fmt & NL_FORMAT_ITALIC) ? 1 : 0,
                   (fmt & NL_FORMAT_UNDERLINE) ? 1 : 0);
          sb_append(&lines_sb, num);
          sb_append(&lines_sb, adv_sb.data);
          sb_append(&lines_sb, "}");
          free(adv_sb.data);

          run_x += run_w;
          ri = rj;
        }
        sb_append(&lines_sb, "]}");
      }
      y += line_h;
      line_start = line_end;
    }
    y += 4000;
  }

  /* Emit flat placeholder blocks for any unsupported w:tbl constructs */
  for (size_t ui = 0; ui < doc->n_unsupported; ui++) {
    if (strcmp(doc->unsupported[ui].construct, "w:tbl") == 0) {
      int32_t bh = 24000;
      bool bvis = !use_range || ((uint64_t)(y + bh) > y_from && (uint64_t)y < y_to);
      if (bvis) {
        if (!first_block) sb_append(&blocks_sb, ",");
        first_block = false;
        snprintf(num, sizeof(num),
                 "{\"kind\":\"table\",\"para_after\":%zu,\"y\":%d,\"h\":%d,\"label\":\"Table (not editable in this version)\"}",
                 doc->cur.n_paras > 0 ? doc->cur.n_paras - 1 : 0, y, bh);
        sb_append(&blocks_sb, num);
      }
      y += bh + 4000;
    }
  }

  uint64_t total_h = (uint64_t)(y + margin);
  if (total_h < (uint64_t)page_h) total_h = (uint64_t)page_h;
  uint64_t pages = (total_h + (uint64_t)page_h - 1) / (uint64_t)page_h;

  StrBuf out = {0};
  snprintf(num, sizeof(num),
           "{\"v\":1,\"page\":{\"w\":%d,\"h\":%d,\"margin\":%d,\"margins\":{\"top\":%d,\"right\":%d,\"bottom\":%d,\"left\":%d}},\"pages\":%llu,\"total_h\":%llu,\"rev\":%llu,\"lines\":[",
           page_w, page_h, margin, margin, margin, margin, margin,
           (unsigned long long)pages,
           (unsigned long long)total_h,
           (unsigned long long)doc->layout_rev);
  sb_append(&out, num);
  if (lines_sb.data) sb_append(&out, lines_sb.data);
  sb_append(&out, "],\"blocks\":[");
  if (blocks_sb.data) sb_append(&out, blocks_sb.data);
  sb_append(&out, "],\"caret_stops\":\"advances\"}");

  free(lines_sb.data);
  free(blocks_sb.data);

  int32_t rc = alloc_str_buf(ctx, out.data, out_buf);
  free(out.data);
  return rc;
}

int32_t nl_doc_layout(uint64_t ctx_id, uint64_t doc_id, uint32_t width_milli_pt, uint64_t *out_buf) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_buf) return NL_E_INVALID_ARG;
  return fake_layout_impl(ctx, doc, width_milli_pt, false, 0, 0, out_buf);
}

int32_t nl_doc_layout_range(uint64_t ctx_id, uint64_t doc_id, uint32_t width_milli_pt,
                            uint64_t y_from, uint64_t y_to, uint64_t *out_buf) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  FakeDoc *doc = find_doc(ctx, doc_id);
  if (!doc) return NL_E_INVALID_HANDLE;
  if (!out_buf) return NL_E_INVALID_ARG;
  return fake_layout_impl(ctx, doc, width_milli_pt, true, y_from, y_to, out_buf);
}

int32_t nl_command_list(uint64_t ctx_id, uint64_t *out_buf) {
  FakeCtx *ctx = find_ctx(ctx_id);
  if (!ctx) return NL_E_INVALID_HANDLE;
  if (!out_buf) return NL_E_INVALID_ARG;
  static const char *cmds =
      "["
      "{\"command_id\":\"file.new\",\"label\":\"New\",\"shortcut_win\":\"Ctrl+N\",\"shortcut_mac\":\"Cmd+N\",\"tab\":\"File\",\"group\":\"Backstage\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"file.open\",\"label\":\"Open\",\"shortcut_win\":\"Ctrl+O\",\"shortcut_mac\":\"Cmd+O\",\"tab\":\"File\",\"group\":\"Backstage\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"file.save\",\"label\":\"Save\",\"shortcut_win\":\"Ctrl+S\",\"shortcut_mac\":\"Cmd+S\",\"tab\":\"File\",\"group\":\"Backstage\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"file.save_as\",\"label\":\"Save As\",\"shortcut_win\":\"F12\",\"shortcut_mac\":\"Cmd+Shift+S\",\"tab\":\"File\",\"group\":\"Backstage\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"file.info\",\"label\":\"Document Info\",\"shortcut_win\":\"-\",\"shortcut_mac\":\"-\",\"tab\":\"File\",\"group\":\"Backstage\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"edit.undo\",\"label\":\"Undo\",\"shortcut_win\":\"Ctrl+Z\",\"shortcut_mac\":\"Cmd+Z\",\"tab\":\"\",\"group\":\"Quick access\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"edit.redo\",\"label\":\"Redo\",\"shortcut_win\":\"Ctrl+Y\",\"shortcut_mac\":\"Cmd+Shift+Z\",\"tab\":\"\",\"group\":\"Quick access\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"format.bold\",\"label\":\"Bold\",\"shortcut_win\":\"Ctrl+B\",\"shortcut_mac\":\"Cmd+B\",\"tab\":\"Home\",\"group\":\"Font\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"format.italic\",\"label\":\"Italic\",\"shortcut_win\":\"Ctrl+I\",\"shortcut_mac\":\"Cmd+I\",\"tab\":\"Home\",\"group\":\"Font\",\"milestone\":\"G1\"},"
      "{\"command_id\":\"format.underline\",\"label\":\"Underline\",\"shortcut_win\":\"Ctrl+U\",\"shortcut_mac\":\"Cmd+U\",\"tab\":\"Home\",\"group\":\"Font\",\"milestone\":\"G1\"}"
      "]";
  return alloc_str_buf(ctx, cmds, out_buf);
}
