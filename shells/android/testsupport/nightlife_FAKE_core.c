/*
 * FAKE TEST DOUBLE. NOT the NightWord engine.
 *
 * Implements nightlife.h with trivial behaviour so the Android shell can be built and
 * clicked through before the Blood core exists. It is compiled only for debug builds, and
 * only when app/src/main/jniLibs/<abi>/libnightlife_core.so is absent.
 *
 * What is deliberately crude: DOCX reading is a tag scan of word/document.xml (paragraphs,
 * runs, b/i/u, tab); saving writes a three-part package and drops everything else; layout is
 * greedy wrapping with ASCII advances; there is one "unsupported" rule (tables).
 */
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "nightlife.h"
#include "nightlife_FAKE_advances.h"

/* The app's build looks for this string and refuses to ship a library that has it. */
__attribute__((used, visibility("default"))) const char nightlife_FAKE_marker[] = "NIGHTLIFE_FAKE_CORE";

#define MAX_HANDLES 4096
#define UNDO_DEPTH 100
#define FONT_SIZE 11000
#define LINE_H 17000
#define BASELINE 13000
#define MARGIN 72000
#define PAGE_H 792000

/* ---------- trap record ---------- */

static _Thread_local int32_t trap_code;
static _Thread_local const char *trap_msg = "";

int32_t blood_thread_enter(void) { return 0; }
void blood_thread_leave(void) {}
int32_t blood_last_trap_code(void) { return trap_code; }
const char *blood_last_trap_msg(void) { return trap_msg; }

/* ---------- growable byte string ---------- */

typedef struct { uint8_t *p; size_t n, cap; } Str;

static void str_reserve(Str *s, size_t extra) {
    if (s->n + extra <= s->cap) return;
    size_t cap = s->cap ? s->cap : 64;
    while (cap < s->n + extra) cap *= 2;
    s->p = realloc(s->p, cap);
    s->cap = cap;
}
static void str_add(Str *s, const void *d, size_t n) {
    str_reserve(s, n);
    if (n) memcpy(s->p + s->n, d, n);
    s->n += n;
}
static void str_puts(Str *s, const char *z) { str_add(s, z, strlen(z)); }
static void str_printf(Str *s, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    str_add(s, tmp, (size_t)n);
}

/* ---------- model: paragraphs of text with one format mask per byte ---------- */

typedef struct { uint8_t *text, *fmt; size_t n, cap; } Para;
typedef struct { Para *p; size_t n, cap; } Model;

static void para_insert(Para *p, size_t at, const uint8_t *t, const uint8_t *f, uint8_t fill, size_t n) {
    if (p->n + n > p->cap) {
        size_t cap = p->cap ? p->cap : 32;
        while (cap < p->n + n) cap *= 2;
        p->text = realloc(p->text, cap);
        p->fmt = realloc(p->fmt, cap);
        p->cap = cap;
    }
    if (n == 0) return;
    memmove(p->text + at + n, p->text + at, p->n - at);
    memmove(p->fmt + at + n, p->fmt + at, p->n - at);
    memcpy(p->text + at, t, n);
    if (f) memcpy(p->fmt + at, f, n);
    else memset(p->fmt + at, fill, n);
    p->n += n;
}
static void para_erase(Para *p, size_t at, size_t n) {
    if (n == 0) return;
    memmove(p->text + at, p->text + at + n, p->n - at - n);
    memmove(p->fmt + at, p->fmt + at + n, p->n - at - n);
    p->n -= n;
}
static void para_free(Para *p) { free(p->text); free(p->fmt); memset(p, 0, sizeof *p); }

static Para *model_add(Model *m, size_t at) {
    if (m->n == m->cap) {
        m->cap = m->cap ? m->cap * 2 : 8;
        m->p = realloc(m->p, m->cap * sizeof(Para));
    }
    memmove(m->p + at + 1, m->p + at, (m->n - at) * sizeof(Para));
    memset(&m->p[at], 0, sizeof(Para));
    m->n++;
    return &m->p[at];
}
static void model_remove(Model *m, size_t at) {
    para_free(&m->p[at]);
    memmove(m->p + at, m->p + at + 1, (m->n - at - 1) * sizeof(Para));
    m->n--;
}
static void model_free(Model *m) {
    for (size_t i = 0; i < m->n; i++) para_free(&m->p[i]);
    free(m->p);
    memset(m, 0, sizeof *m);
}
static Model model_copy(const Model *m) {
    Model c = {0};
    for (size_t i = 0; i < m->n; i++) {
        Para *p = model_add(&c, i);
        para_insert(p, 0, m->p[i].text, m->p[i].fmt, 0, m->p[i].n);
    }
    return c;
}

typedef struct {
    Model model, pre;
    Model undo[UNDO_DEPTH], redo[UNDO_DEPTH];
    int nundo, nredo;
    uint32_t dirty, tables;
    uint64_t edits, saved_edits;
    int saved;
    int touched;
    uint64_t open_txn;
} Doc;

typedef struct { uint64_t doc; } Txn;
typedef struct { pthread_t thread; uint64_t last_error; char msg[160]; } Ctx;

/* ---------- handles ---------- */

enum { H_FREE, H_CTX, H_BUF, H_DOC, H_TXN };
typedef struct { int kind; uint32_t gen; uint64_t ctx; void *obj; } Slot;
static Slot slots[MAX_HANDLES];

static uint64_t handle_new(int kind, uint64_t ctx, void *obj) {
    for (uint32_t i = 0; i < MAX_HANDLES; i++) {
        if (slots[i].kind == H_FREE) {
            slots[i].kind = kind;
            slots[i].ctx = ctx;
            slots[i].obj = obj;
            slots[i].gen++;
            return ((uint64_t)slots[i].gen << 16) | (i + 1);
        }
    }
    return 0;
}
static void *handle_get(uint64_t h, int kind, uint64_t ctx) {
    uint32_t i = (uint32_t)(h & 0xffff);
    if (i == 0 || i > MAX_HANDLES) return NULL;
    Slot *s = &slots[i - 1];
    if (s->kind != kind || s->gen != (uint32_t)(h >> 16) || (ctx && s->ctx != ctx)) return NULL;
    return s->obj;
}
static void handle_release(uint64_t h) { slots[(h & 0xffff) - 1].kind = H_FREE; }

static int32_t fail(Ctx *c, int32_t status, const char *msg) {
    if (c) snprintf(c->msg, sizeof c->msg, "%s", msg);
    return status;
}

#define CTX(c)                                                   \
    trap_code = 0;                                               \
    Ctx *c = handle_get(ctx, H_CTX, 0);                          \
    if (!c) return NL_E_INVALID_HANDLE;                          \
    if (!pthread_equal(c->thread, pthread_self())) return NL_E_THREAD

#define DOC(d)                                                   \
    Doc *d = handle_get(doc, H_DOC, ctx);                        \
    if (!d) return fail(c, NL_E_INVALID_HANDLE, "Unknown document handle")

static uint64_t buf_new(uint64_t ctx, Str s) {
    Str *b = malloc(sizeof *b);
    *b = s;
    return handle_new(H_BUF, ctx, b);
}

/* ---------- context and buffers ---------- */

uint32_t nl_abi_version(void) { trap_code = 0; return 0x00010004; }

int32_t nl_ctx_new(uint32_t major, uint32_t minor, uint64_t *out) {
    trap_code = 0;
    if (major != 1 || minor > 4) return NL_E_VERSION;
    Ctx *c = calloc(1, sizeof *c);
    c->thread = pthread_self();
    *out = handle_new(H_CTX, 0, c);
    return NL_OK;
}

static void doc_free(Doc *d) {
    model_free(&d->model);
    model_free(&d->pre);
    for (int i = 0; i < d->nundo; i++) model_free(&d->undo[i]);
    for (int i = 0; i < d->nredo; i++) model_free(&d->redo[i]);
    free(d);
}

int32_t nl_ctx_free(uint64_t ctx) {
    CTX(c);
    for (uint32_t i = 0; i < MAX_HANDLES; i++) {
        Slot *s = &slots[i];
        if (s->kind == H_FREE || s->ctx != ctx) continue;
        if (s->kind == H_BUF) { free(((Str *)s->obj)->p); free(s->obj); }
        else if (s->kind == H_DOC) doc_free(s->obj);
        else free(s->obj);
        s->kind = H_FREE;
    }
    free(c);
    handle_release(ctx);
    return NL_OK;
}

int32_t nl_ctx_last_error(uint64_t ctx, uint64_t *out) {
    CTX(c);
    Str s = {0};
    str_puts(&s, c->msg);
    *out = buf_new(ctx, s);
    return NL_OK;
}

int32_t nl_buf_len(uint64_t ctx, uint64_t buf, uint64_t *out) {
    CTX(c);
    Str *b = handle_get(buf, H_BUF, ctx);
    if (!b) return fail(c, NL_E_INVALID_HANDLE, "Unknown buffer handle");
    *out = b->n;
    return NL_OK;
}
int32_t nl_buf_copy(uint64_t ctx, uint64_t buf, uint8_t *dst, size_t len) {
    CTX(c);
    Str *b = handle_get(buf, H_BUF, ctx);
    if (!b) return fail(c, NL_E_INVALID_HANDLE, "Unknown buffer handle");
    if (len < b->n) return fail(c, NL_E_RANGE, "Destination too small");
    if (b->n) memcpy(dst, b->p, b->n);
    return NL_OK;
}
int32_t nl_buf_free(uint64_t ctx, uint64_t buf) {
    CTX(c);
    Str *b = handle_get(buf, H_BUF, ctx);
    if (!b) return fail(c, NL_E_INVALID_HANDLE, "Unknown buffer handle");
    free(b->p);
    free(b);
    handle_release(buf);
    return NL_OK;
}

/* ---------- minimal zip ---------- */

static uint32_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | (rd16(p + 2) << 16); }

static int zip_read(const uint8_t *z, size_t len, const char *name, Str *out) {
    if (len < 22) return 0;
    size_t eocd = len - 22;
    while (rd32(z + eocd) != 0x06054b50) {
        if (eocd == 0 || len - eocd > 66000) return 0;
        eocd--;
    }
    size_t count = rd16(z + eocd + 10), at = rd32(z + eocd + 16), want = strlen(name);
    for (size_t i = 0; i < count; i++) {
        if (at + 46 > len || rd32(z + at) != 0x02014b50) return 0;
        uint32_t method = rd16(z + at + 10), csize = rd32(z + at + 20), usize = rd32(z + at + 24);
        uint32_t nlen = rd16(z + at + 28), elen = rd16(z + at + 30), clen = rd16(z + at + 32);
        size_t local = rd32(z + at + 42);
        if (at + 46 + nlen > len) return 0;
        if (nlen == want && memcmp(z + at + 46, name, want) == 0) {
            if (local + 30 > len || usize > (64u << 20)) return 0;
            size_t data = local + 30 + rd16(z + local + 26) + rd16(z + local + 28);
            if (data > len || csize > len - data) return 0;
            str_reserve(out, usize + 1);
            if (method == 0) {
                str_add(out, z + data, csize);
                return 1;
            }
            z_stream s = {0};
            if (method != 8 || inflateInit2(&s, -MAX_WBITS) != Z_OK) return 0;
            s.next_in = (Bytef *)(z + data);
            s.avail_in = csize;
            s.next_out = out->p;
            s.avail_out = usize;
            int rc = inflate(&s, Z_FINISH);
            out->n = s.total_out;
            inflateEnd(&s);
            return rc == Z_STREAM_END;
        }
        at += 46 + nlen + elen + clen;
    }
    return 0;
}

static void wr16(Str *s, uint32_t v) { uint8_t b[2] = {v, v >> 8}; str_add(s, b, 2); }
static void wr32(Str *s, uint32_t v) { wr16(s, v); wr16(s, v >> 16); }

static void zip_write(Str *z, const char **names, const Str *data, int n) {
    uint32_t offsets[8], crcs[8];
    for (int i = 0; i < n; i++) {
        offsets[i] = z->n;
        crcs[i] = crc32(0, data[i].p, data[i].n);
        wr32(z, 0x04034b50); wr16(z, 20); wr16(z, 0); wr16(z, 0); wr32(z, 0x00210000);
        wr32(z, crcs[i]); wr32(z, data[i].n); wr32(z, data[i].n);
        wr16(z, strlen(names[i])); wr16(z, 0);
        str_puts(z, names[i]);
        str_add(z, data[i].p, data[i].n);
    }
    uint32_t cd = z->n;
    for (int i = 0; i < n; i++) {
        wr32(z, 0x02014b50); wr16(z, 20); wr16(z, 20); wr16(z, 0); wr16(z, 0); wr32(z, 0x00210000);
        wr32(z, crcs[i]); wr32(z, data[i].n); wr32(z, data[i].n);
        wr16(z, strlen(names[i])); wr16(z, 0); wr16(z, 0); wr16(z, 0); wr16(z, 0); wr32(z, 0);
        wr32(z, offsets[i]);
        str_puts(z, names[i]);
    }
    uint32_t size = z->n - cd;
    wr32(z, 0x06054b50); wr16(z, 0); wr16(z, 0); wr16(z, n); wr16(z, n); wr32(z, size); wr32(z, cd); wr16(z, 0);
}

/* ---------- DOCX in/out ---------- */

static void utf8_put(Str *s, uint32_t cp) {
    uint8_t b[4];
    int n;
    if (cp < 0x80) { b[0] = cp; n = 1; }
    else if (cp < 0x800) { b[0] = 0xc0 | (cp >> 6); b[1] = 0x80 | (cp & 63); n = 2; }
    else if (cp < 0x10000) { b[0] = 0xe0 | (cp >> 12); b[1] = 0x80 | ((cp >> 6) & 63); b[2] = 0x80 | (cp & 63); n = 3; }
    else { b[0] = 0xf0 | (cp >> 18); b[1] = 0x80 | ((cp >> 12) & 63); b[2] = 0x80 | ((cp >> 6) & 63); b[3] = 0x80 | (cp & 63); n = 4; }
    str_add(s, b, n);
}

static void xml_unescape(const char *p, const char *end, Str *out) {
    while (p < end) {
        if (*p != '&') { str_add(out, p++, 1); continue; }
        const char *semi = memchr(p, ';', end - p);
        if (!semi) { str_add(out, p++, 1); continue; }
        if (!strncmp(p, "&amp;", 5)) str_puts(out, "&");
        else if (!strncmp(p, "&lt;", 4)) str_puts(out, "<");
        else if (!strncmp(p, "&gt;", 4)) str_puts(out, ">");
        else if (!strncmp(p, "&quot;", 6)) str_puts(out, "\"");
        else if (!strncmp(p, "&apos;", 6)) str_puts(out, "'");
        else if (p[1] == '#') utf8_put(out, strtoul(p + (p[2] == 'x' ? 3 : 2), NULL, p[2] == 'x' ? 16 : 10));
        p = semi + 1;
    }
}

static int tag_is(const char *tag, const char *end, const char *name) {
    size_t n = strlen(name);
    if ((size_t)(end - tag) < n || memcmp(tag, name, n)) return 0;
    char c = tag + n < end ? tag[n] : '>';
    return c == '>' || c == '/' || c == ' ' || c == '\n' || c == '\r' || c == '\t';
}

static int docx_parse(const char *x, Doc *d) {
    Para *p = NULL;
    uint8_t fmt = 0;
    int in_rpr = 0, in_ppr = 0, tbl = 0, seen_body = 0;
    const char *t = x;
    while ((t = strchr(t, '<')) != NULL) {
        const char *tag = t + 1, *end = strchr(tag, '>');
        if (!end) break;
        int closing = *tag == '/';
        if (closing) tag++;
        int self = !closing && end[-1] == '/';
        if (tag_is(tag, end, "w:body")) seen_body = 1;
        else if (tag_is(tag, end, "w:tbl")) {
            if (closing) tbl--;
            else if (!self) { if (tbl++ == 0) d->tables++; }
        } else if (tbl) {
        } else if (tag_is(tag, end, "w:p")) {
            if (closing) p = NULL;
            else { p = model_add(&d->model, d->model.n); if (self) p = NULL; }
        } else if (tag_is(tag, end, "w:pPr")) in_ppr = !closing && !self;
        else if (tag_is(tag, end, "w:rPr")) in_rpr = !closing && !self && !in_ppr;
        else if (tag_is(tag, end, "w:r")) { if (!self) fmt = 0; }
        else if (in_rpr && !closing) {
            const char *off0 = strstr(tag, "w:val=\"0\""), *offf = strstr(tag, "w:val=\"false\""), *offn = strstr(tag, "w:val=\"none\"");
            int off = (off0 && off0 < end) || (offf && offf < end) || (offn && offn < end);
            if (tag_is(tag, end, "w:b") && !off) fmt |= 1;
            if (tag_is(tag, end, "w:i") && !off) fmt |= 2;
            if (tag_is(tag, end, "w:u") && !off) fmt |= 4;
        } else if (p && !closing && !in_ppr && tag_is(tag, end, "w:tab")) {
            para_insert(p, p->n, (const uint8_t *)"\t", NULL, fmt, 1);
        } else if (p && !closing && !self && tag_is(tag, end, "w:t")) {
            const char *stop = strchr(end + 1, '<');
            if (!stop) break;
            Str s = {0};
            xml_unescape(end + 1, stop, &s);
            para_insert(p, p->n, s.p, NULL, fmt, s.n);
            free(s.p);
            end = stop - 1;
        }
        t = end + 1;
    }
    return seen_body;
}

static void docx_write(const Doc *d, Str *out) {
    Str x = {0}, types = {0}, rels = {0};
    str_puts(&x, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                 "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>");
    for (size_t i = 0; i < d->model.n; i++) {
        const Para *p = &d->model.p[i];
        str_puts(&x, "<w:p>");
        size_t a = 0;
        while (a < p->n) {
            size_t b = a + 1;
            while (b < p->n && p->fmt[b] == p->fmt[a]) b++;
            str_puts(&x, "<w:r>");
            if (p->fmt[a]) {
                str_puts(&x, "<w:rPr>");
                if (p->fmt[a] & 1) str_puts(&x, "<w:b/>");
                if (p->fmt[a] & 2) str_puts(&x, "<w:i/>");
                if (p->fmt[a] & 4) str_puts(&x, "<w:u w:val=\"single\"/>");
                str_puts(&x, "</w:rPr>");
            }
            str_puts(&x, "<w:t xml:space=\"preserve\">");
            for (size_t k = a; k < b; k++) {
                uint8_t c = p->text[k];
                if (c == '&') str_puts(&x, "&amp;");
                else if (c == '<') str_puts(&x, "&lt;");
                else if (c == '>') str_puts(&x, "&gt;");
                else if (c == '\t') str_puts(&x, "</w:t><w:tab/><w:t xml:space=\"preserve\">");
                else if (c >= 0x20) str_add(&x, &c, 1);
            }
            str_puts(&x, "</w:t></w:r>");
            a = b;
        }
        str_puts(&x, "</w:p>");
    }
    str_puts(&x, "</w:body></w:document>");
    str_puts(&types, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                     "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                     "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/></Types>");
    str_puts(&rels, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                    "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>");
    const char *names[] = {"[Content_Types].xml", "_rels/.rels", "word/document.xml"};
    Str parts[] = {types, rels, x};
    zip_write(out, names, parts, 3);
    free(x.p); free(types.p); free(rels.p);
}

/* ---------- documents ---------- */

int32_t nl_doc_new(uint64_t ctx, uint64_t *out) {
    CTX(c);
    Doc *d = calloc(1, sizeof *d);
    model_add(&d->model, 0);
    *out = handle_new(H_DOC, ctx, d);
    return NL_OK;
}

int32_t nl_doc_open_docx(uint64_t ctx, const uint8_t *bytes, size_t len, uint64_t *out) {
    CTX(c);
    if (len >= 8 && !memcmp(bytes, "\xd0\xcf\x11\xe0", 4))
        return fail(c, NL_E_UNSUPPORTED, "Encrypted or legacy binary files are not supported");
    Str x = {0};
    if (!zip_read(bytes, len, "word/document.xml", &x)) {
        free(x.p);
        return fail(c, NL_E_FORMAT, "The file is not a readable DOCX package");
    }
    str_add(&x, "", 1);
    Doc *d = calloc(1, sizeof *d);
    int ok = docx_parse((const char *)x.p, d);
    free(x.p);
    if (!ok) {
        doc_free(d);
        return fail(c, NL_E_FORMAT, "word/document.xml has no body");
    }
    if (d->model.n == 0) model_add(&d->model, 0);
    *out = handle_new(H_DOC, ctx, d);
    return NL_OK;
}

int32_t nl_doc_save_docx(uint64_t ctx, uint64_t doc, uint64_t *out) {
    CTX(c);
    DOC(d);
    Str s = {0};
    docx_write(d, &s);
    d->saved = 1;
    d->saved_edits = d->edits;
    *out = buf_new(ctx, s);
    return NL_OK;
}

int32_t nl_doc_close(uint64_t ctx, uint64_t doc) {
    CTX(c);
    DOC(d);
    if (d->open_txn) { free(handle_get(d->open_txn, H_TXN, ctx)); handle_release(d->open_txn); }
    doc_free(d);
    handle_release(doc);
    return NL_OK;
}

int32_t nl_doc_paragraph_count(uint64_t ctx, uint64_t doc, uint64_t *out) {
    CTX(c);
    DOC(d);
    *out = d->model.n;
    return NL_OK;
}
int32_t nl_doc_paragraph_text(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t *out) {
    CTX(c);
    DOC(d);
    if (para >= d->model.n) return fail(c, NL_E_RANGE, "Paragraph index out of range");
    Str s = {0};
    str_add(&s, d->model.p[para].text, d->model.p[para].n);
    *out = buf_new(ctx, s);
    return NL_OK;
}
int32_t nl_doc_fidelity_report(uint64_t ctx, uint64_t doc, uint64_t *out) {
    CTX(c);
    DOC(d);
    Str s = {0};
    str_puts(&s, "{\"format\":\"docx\",\"level\":\"F1\",\"preserved_parts\":[],\"unsupported\":[");
    if (d->tables)
        str_printf(&s, "{\"construct\":\"w:tbl\",\"count\":%u,\"handling\":\"dropped-on-edit\",\"location\":\"word/document.xml\"}", d->tables);
    str_printf(&s, "],\"content_loss\":%s}", d->tables ? "true" : "false");
    *out = buf_new(ctx, s);
    return NL_OK;
}
int32_t nl_doc_is_dirty(uint64_t ctx, uint64_t doc, uint32_t *out) {
    CTX(c);
    DOC(d);
    *out = d->dirty;
    return NL_OK;
}

int32_t nl_doc_mark_saved(uint64_t ctx, uint64_t doc) {
    CTX(c);
    DOC(d);
    if (!d->saved) return fail(c, NL_E_INVALID_ARG, "The document was never saved");
    if (d->edits == d->saved_edits) d->dirty = 0;
    return NL_OK;
}

/* For WORD_START and WORD_END a letter or digit is an ASCII one or any non-ASCII byte. */
static int word_byte(uint8_t b) { return b >= 0x80 || isalnum(b); }

static int word_edge(const Para *p, size_t at, uint32_t kind) {
    int before = at > 0 && word_byte((uint8_t)p->text[at - 1]);
    int after = at < p->n && word_byte((uint8_t)p->text[at]);
    return kind == NL_BOUNDARY_WORD_START ? after && !before : before && !after;
}

/* Crude on purpose: a "grapheme" is one code point and a WORD is a run of spaces or of non-spaces. */
int32_t nl_doc_boundary(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t off, uint32_t kind, uint32_t dir, uint64_t *out) {
    CTX(c);
    DOC(d);
    *out = 0;
    if (para >= d->model.n || off > d->model.p[para].n) return fail(c, NL_E_RANGE, "Position out of range");
    const Para *p = &d->model.p[para];
    size_t at = off;
    if (kind == NL_BOUNDARY_WORD_START || kind == NL_BOUNDARY_WORD_END) {
        if (dir == NL_DIR_NEXT) {
            do at++; while (at < p->n && !word_edge(p, at, kind));
            if (at > p->n) at = p->n;
        } else if (at > 0) {
            do at--; while (at > 0 && !word_edge(p, at, kind));
        }
        *out = at;
        return NL_OK;
    }
    for (;;) {
        if (dir == NL_DIR_NEXT) {
            if (at >= p->n) break;
            do at++; while (at < p->n && (p->text[at] & 0xc0) == 0x80);
        } else {
            if (at == 0) break;
            do at--; while (at > 0 && (p->text[at] & 0xc0) == 0x80);
        }
        if (kind != NL_BOUNDARY_WORD || at == 0 || at >= p->n || (p->text[at] == ' ') != (p->text[at - 1] == ' ')) break;
    }
    *out = at;
    return NL_OK;
}

/* ---------- transactions ---------- */

int32_t nl_txn_begin(uint64_t ctx, uint64_t doc, uint64_t *out) {
    CTX(c);
    DOC(d);
    if (d->open_txn) return fail(c, NL_E_TXN_STATE, "A transaction is already open");
    Txn *t = malloc(sizeof *t);
    t->doc = doc;
    d->pre = model_copy(&d->model);
    d->touched = 0;
    d->open_txn = handle_new(H_TXN, ctx, t);
    *out = d->open_txn;
    return NL_OK;
}

#define TXN(d)                                                                   \
    Txn *t = handle_get(txn, H_TXN, ctx);                                        \
    if (!t) return fail(c, NL_E_TXN_STATE, "The transaction is closed");         \
    Doc *d = handle_get(t->doc, H_DOC, ctx);                                     \
    if (!d) return fail(c, NL_E_INVALID_HANDLE, "Unknown document handle")

static int boundary(const Para *p, uint64_t off) { return off <= p->n && (off == p->n || (p->text[off] & 0xc0) != 0x80); }

static int utf8_valid(const uint8_t *s, size_t n) {
    for (size_t i = 0; i < n;) {
        uint8_t c = s[i];
        int k = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (k < 0 || i + k >= n) return 0;
        for (int j = 1; j <= k; j++) if ((s[i + j] & 0xc0) != 0x80) return 0;
        i += k + 1;
    }
    return 1;
}

int32_t nl_txn_insert_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t off, const uint8_t *text, size_t len) {
    CTX(c);
    TXN(d);
    /* Test hook: lets instrumented tests exercise the shell's trap handling. */
    if (len == 5 && !memcmp(text, "\x01TRAP", 5)) { trap_code = 7; trap_msg = "FAKE trap requested by test"; return 0; }
    if (!utf8_valid(text, len)) return fail(c, NL_E_UTF8, "Text is not valid UTF-8");
    if (para >= d->model.n || !boundary(&d->model.p[para], off)) return fail(c, NL_E_RANGE, "Insert position out of range");
    size_t at = para;
    uint8_t fmt = 0;
    if (d->model.p[at].n) fmt = d->model.p[at].fmt[off ? off - 1 : 0];
    size_t pos = off, start = 0;
    if (len) d->touched = 1;
    for (size_t i = 0; i <= len; i++) {
        if (i < len && text[i] != '\n') continue;
        para_insert(&d->model.p[at], pos, text + start, NULL, fmt, i - start);
        pos += i - start;
        if (i < len) {
            Para *np = model_add(&d->model, at + 1);
            Para *op = &d->model.p[at];
            para_insert(np, 0, op->text + pos, op->fmt + pos, 0, op->n - pos);
            op->n = pos;
            at++;
            pos = 0;
        }
        start = i + 1;
    }
    return NL_OK;
}

int32_t nl_txn_delete_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t off, uint64_t len) {
    CTX(c);
    TXN(d);
    if (para >= d->model.n || !boundary(&d->model.p[para], off)) return fail(c, NL_E_RANGE, "Delete position out of range");
    if (len) d->touched = 1;
    while (len > 0) {
        Para *p = &d->model.p[para];
        if (off < p->n) {
            size_t take = p->n - off < len ? p->n - off : len;
            para_erase(p, off, take);
            len -= take;
        } else {
            if (para + 1 >= d->model.n) return fail(c, NL_E_RANGE, "Delete runs past the end of the document");
            Para *next = &d->model.p[para + 1];
            para_insert(p, p->n, next->text, next->fmt, 0, next->n);
            model_remove(&d->model, para + 1);
            len--;
        }
    }
    return NL_OK;
}

int32_t nl_txn_set_format(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t off, uint64_t len, uint32_t mask, uint32_t values) {
    CTX(c);
    TXN(d);
    if (para >= d->model.n || off + len > d->model.p[para].n) return fail(c, NL_E_RANGE, "Format range out of range");
    for (size_t i = off; i < off + len; i++) {
        uint8_t next = (d->model.p[para].fmt[i] & ~mask) | (values & mask);
        if (next != d->model.p[para].fmt[i]) d->touched = 1;
        d->model.p[para].fmt[i] = next;
    }
    return NL_OK;
}

static void push(Model *stack, int *n, Model m) {
    if (*n == UNDO_DEPTH) {
        model_free(&stack[0]);
        memmove(stack, stack + 1, (UNDO_DEPTH - 1) * sizeof(Model));
        (*n)--;
    }
    stack[(*n)++] = m;
}

static int32_t txn_end(uint64_t ctx, uint64_t txn, int commit) {
    CTX(c);
    TXN(d);
    if (commit && !d->touched) {
        model_free(&d->pre);
    } else if (commit) {
        push(d->undo, &d->nundo, d->pre);
        for (int i = 0; i < d->nredo; i++) model_free(&d->redo[i]);
        d->nredo = 0;
        d->dirty = 1;
        d->edits++;
        memset(&d->pre, 0, sizeof d->pre);
    } else {
        model_free(&d->model);
        d->model = d->pre;
        memset(&d->pre, 0, sizeof d->pre);
    }
    d->open_txn = 0;
    free(t);
    handle_release(txn);
    return NL_OK;
}
int32_t nl_txn_commit(uint64_t ctx, uint64_t txn) { return txn_end(ctx, txn, 1); }
int32_t nl_txn_abort(uint64_t ctx, uint64_t txn) { return txn_end(ctx, txn, 0); }

int32_t nl_doc_undo(uint64_t ctx, uint64_t doc, uint32_t *did) {
    CTX(c);
    DOC(d);
    *did = 0;
    if (d->open_txn) return fail(c, NL_E_TXN_STATE, "A transaction is open");
    if (!d->nundo) return NL_OK;
    push(d->redo, &d->nredo, d->model);
    d->model = d->undo[--d->nundo];
    d->dirty = 1;
    d->edits++;
    *did = 1;
    return NL_OK;
}
int32_t nl_doc_redo(uint64_t ctx, uint64_t doc, uint32_t *did) {
    CTX(c);
    DOC(d);
    *did = 0;
    if (d->open_txn) return fail(c, NL_E_TXN_STATE, "A transaction is open");
    if (!d->nredo) return NL_OK;
    push(d->undo, &d->nundo, d->model);
    d->model = d->redo[--d->nredo];
    d->dirty = 1;
    d->edits++;
    *did = 1;
    return NL_OK;
}

/* ---------- layout ---------- */

static size_t utf8_len(uint8_t c) { return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4; }

static uint32_t advance(const Para *p, size_t i) {
    static const unsigned short *tables[4] = {FAKE_ADV_0, FAKE_ADV_1, FAKE_ADV_2, FAKE_ADV_3};
    uint8_t c = p->text[i];
    uint32_t units = (c >= 32 && c < 127) ? tables[p->fmt[i] & 3][c - 32] : c == '\t' ? 4096 : 1024;
    return units * FONT_SIZE / 2048;
}

static void json_text(Str *s, const uint8_t *t, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint8_t c = t[i];
        if (c == '"' || c == '\\') { str_puts(s, "\\"); str_add(s, &c, 1); }
        else if (c < 0x20) str_printf(s, "\\u%04x", c);
        else str_add(s, &c, 1);
    }
}

static void emit_line(Str *s, const Para *p, size_t para, size_t a, size_t b, uint32_t y, uint32_t margin, int *first,
                      uint64_t from, uint64_t to) {
    if (y >= to || y + LINE_H <= from) return;
    str_printf(s, "%s{\"para\":%zu,\"y\":%u,\"baseline\":%u,\"h\":%d,\"runs\":[", *first ? "" : ",", para, y, y + BASELINE, LINE_H);
    *first = 0;
    uint32_t x = margin;
    if (a >= b) {
        str_printf(s, "{\"x\":%u,\"w\":0,\"text\":\"\",\"byte_start\":%zu,\"font\":\"Carlito\",\"size\":%d,\"b\":0,\"i\":0,\"u\":0,\"advances\":[]}",
                   x, a, FONT_SIZE);
    }
    for (size_t i = a; i < b;) {
        size_t j = i + utf8_len(p->text[i]);
        while (j < b && p->fmt[j] == p->fmt[i]) j += utf8_len(p->text[j]);
        Str adv = {0};
        uint32_t w = 0;
        for (size_t k = i; k < j; k += utf8_len(p->text[k])) {
            str_printf(&adv, "%s%u", k == i ? "" : ",", advance(p, k));
            w += advance(p, k);
        }
        str_printf(s, "%s{\"x\":%u,\"w\":%u,\"text\":\"", i == a ? "" : ",", x, w);
        json_text(s, p->text + i, j - i);
        str_printf(s, "\",\"byte_start\":%zu,\"font\":\"Carlito\",\"size\":%d,\"b\":%d,\"i\":%d,\"u\":%d,\"advances\":[",
                   i, FONT_SIZE, p->fmt[i] & 1, (p->fmt[i] >> 1) & 1, (p->fmt[i] >> 2) & 1);
        str_add(s, adv.p, adv.n);
        str_puts(s, "]}");
        free(adv.p);
        x += w;
        i = j;
    }
    str_puts(s, "]}");
}

static int32_t layout(uint64_t ctx, uint64_t doc, uint32_t width, uint64_t from, uint64_t to, uint64_t *out) {
    CTX(c);
    DOC(d);
    if (width == 0) width = 612000;
    if (from > to) return fail(c, NL_E_INVALID_ARG, "The range is reversed");
    if (width < 36000) return fail(c, NL_E_RANGE, "Page width is too small");
    uint32_t margin = width / 8 < MARGIN ? width / 8 : MARGIN;
    uint32_t column = width - 2 * margin, y = MARGIN;
    Str s = {0};
    str_printf(&s, "{\"v\":1,\"page\":{\"w\":%u,\"h\":%d,\"margin\":%d},\"lines\":[", width, PAGE_H, margin);
    int first = 1;
    for (size_t i = 0; i < d->model.n; i++) {
        const Para *p = &d->model.p[i];
        size_t start = 0;
        do {
            size_t k = start, last_space = 0;
            uint32_t used = 0;
            while (k < p->n) {
                uint32_t a = advance(p, k);
                if (used + a > column && k > start && p->text[k] != ' ') break;
                used += a;
                if (p->text[k] == ' ') last_space = k + 1;
                k += utf8_len(p->text[k]);
            }
            if (k < p->n && last_space > start) k = last_space;
            emit_line(&s, p, i, start, k, y, margin, &first, from, to);
            y += LINE_H;
            start = k;
        } while (start < p->n);
        y += 6000;
    }
    str_printf(&s, "],\"total_h\":%u,\"rev\":%llu,\"pages\":%u}", y + MARGIN, (unsigned long long)d->edits,
               (y + MARGIN + PAGE_H - 1) / PAGE_H);
    *out = buf_new(ctx, s);
    return NL_OK;
}

int32_t nl_doc_layout(uint64_t ctx, uint64_t doc, uint32_t width, uint64_t *out) {
    return layout(ctx, doc, width, 0, UINT64_MAX, out);
}

int32_t nl_doc_layout_range(uint64_t ctx, uint64_t doc, uint32_t width, uint64_t from, uint64_t to, uint64_t *out) {
    return layout(ctx, doc, width, from, to, out);
}

int32_t nl_command_list(uint64_t ctx, uint64_t *out) {
    CTX(c);
    static const char *cmds[][3] = {
        {"file.new", "New", "N"},          {"file.open", "Open", "O"},       {"file.save", "Save", "S"},
        {"file.save_as", "Save As", "F12"}, {"file.close", "Close", "W"},    {"edit.undo", "Undo", "Z"},
        {"edit.redo", "Redo", "Y"},        {"edit.cut", "Cut", "X"},         {"edit.copy", "Copy", "C"},
        {"edit.paste", "Paste", "V"},      {"edit.select_all", "Select All", "A"},
        {"format.bold", "Bold", "B"},      {"format.italic", "Italic", "I"}, {"format.underline", "Underline", "U"},
    };
    Str s = {0};
    str_puts(&s, "{\"v\":1,\"commands\":[");
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        const char *mod = strlen(cmds[i][2]) == 1 ? "Ctrl+" : "";
        str_printf(&s, "%s{\"id\":\"%s\",\"label\":\"%s\",\"shortcut\":{\"default\":\"%s%s\",\"apple\":\"\"},\"owner\":\"fake\"}",
                   i ? "," : "", cmds[i][0], cmds[i][1], mod, cmds[i][2]);
    }
    str_puts(&s, "]}");
    *out = buf_new(ctx, s);
    return NL_OK;
}
