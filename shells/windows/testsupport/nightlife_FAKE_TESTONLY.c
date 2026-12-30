/*
 * TEST ONLY. A stand-in for the document core, contract v1.4, so that the managed code can be tested without it.
 * Never package it and never use it as evidence for the product: "DOCX" bytes here are plain UTF-8 text with '\n' between
 * paragraphs, every character is 5000 milli-points wide, and boundaries are far simpler than UAX #29.
 * It does no locking, holds a fixed number of objects and does not check every argument the real core checks.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OK, INVALID_HANDLE, INVALID_ARG, UTF8, FORMAT, UNSUPPORTED, TXN_STATE, RANGE, VERSION, THREAD, TRAP, INTERNAL };
enum { MAX = 256, DEPTH = 100, ADVANCE = 5000, LINE_H = 13428, ASCENT = 10474, PAGE_H = 792000, MARGIN = 72000 };

/* Text of all paragraphs joined by '\n', with one format byte per text byte. */
typedef struct { char *text; uint8_t *fmt; size_t len; } Model;
typedef struct { Model now, saved, written, begin, undo[DEPTH], redo[DEPTH]; int undos, redos, txn, used; } Doc;
typedef struct { char *p; size_t n; int used; } Buf;

static Doc docs[MAX];
static Buf bufs[MAX];
static size_t paragraph_limit = SIZE_MAX;
static int32_t refuse_whole, refuse_commit, stray_aborts;
static int32_t trap, trap_next, lost, live_buffers, fail_copy, fail_save, whole_layouts, deletes, calls_after_trap;
static char last_error[256];

/* ---- Test controls ---- */
/* The n-th call from now traps. */
void nl_fake_trap_in(int32_t n) { trap_next = n; }
void nl_fake_trap_next(void) { trap_next = 1; }
/* Saving fails as in the real core when its result does not read back: NL_E_INTERNAL, document untouched. */
void nl_fake_fail_save(int32_t on) { fail_save = on; }
void nl_fake_fail_copy(int32_t on) { fail_copy = on; }
/* Typing and formatting may not leave a paragraph longer than this, as with 3 MiB in the real core; Enter and deleting may. 0: no limit. */
void nl_fake_paragraph_limit(int32_t bytes) { paragraph_limit = bytes ? (size_t)bytes : SIZE_MAX; }
/* nl_doc_layout is refused, as for a reply over 64 MiB. */
void nl_fake_refuse_whole_layout(int32_t on) { refuse_whole = on; }
/* nl_txn_commit refuses any change: undoes it, closes the transaction, NL_E_UNSUPPORTED. */
void nl_fake_refuse_commit(int32_t on) { refuse_commit = on; }
/* Calls of nl_txn_abort without an open transaction. */
int32_t nl_fake_stray_aborts(void) { return stray_aborts; }
int32_t nl_fake_live_buffers(void) { return live_buffers; }
int32_t nl_fake_deletes(void) { return deletes; }
/* Calls other than nl_ctx_free since a trap. */
int32_t nl_fake_calls_after_trap(void) { return calls_after_trap; }
int32_t nl_fake_whole_layouts(void) { return whole_layouts; }

int32_t blood_last_trap_code(void) { return trap; }
int32_t blood_thread_enter(void) { return 0; }
void blood_thread_leave(void) {}

static int32_t fail(int32_t status, const char *message) { snprintf(last_error, sizeof last_error, "%s", message); return status; }
/* Every document call starts here: maybe trap, and refuse to work after a trap, as the real core does. */
#define ENTER do { trap = 0; if (lost) { calls_after_trap++; return INTERNAL; } if (trap_next && !--trap_next) { trap = 7; lost = 1; return 0; } } while (0)
#define DOC(d) Doc *doc = d && d <= MAX && docs[d - 1].used ? &docs[d - 1] : NULL; if (!doc) return fail(INVALID_HANDLE, "no such document")
#define TXN(t) Doc *doc = t && t <= MAX && docs[t - 1].used ? &docs[t - 1] : NULL; if (!doc || !doc->txn) return fail(TXN_STATE, "no open transaction")

static Model copy(const Model *m) {
    Model c = { malloc(m->len + 1), malloc(m->len + 1), m->len };
    memcpy(c.text, m->text, m->len + 1);
    memcpy(c.fmt, m->fmt, m->len + 1);
    return c;
}
static void drop(Model *m) { free(m->text); free(m->fmt); memset(m, 0, sizeof *m); }
static int same(const Model *a, const Model *b) { return a->len == b->len && !memcmp(a->text, b->text, a->len) && !memcmp(a->fmt, b->fmt, a->len); }

static uint64_t buffer(const char *p, size_t n) {
    for (int i = 0; i < MAX; i++) if (!bufs[i].used) {
        bufs[i] = (Buf){ malloc(n + 1), n, 1 };
        memcpy(bufs[i].p, p, n);
        live_buffers++;
        return i + 1;
    }
    return 0;
}
static int is_start(unsigned char c) { return (c & 0xC0) != 0x80; }
static size_t para_count(const Model *m) { size_t n = 1; for (size_t i = 0; i < m->len; i++) n += m->text[i] == '\n'; return n; }
/* Byte range of a paragraph in the joined text. */
static int para(const Model *m, uint64_t p, size_t *start, size_t *end) {
    size_t at = 0;
    for (; p; p--) { while (at < m->len && m->text[at] != '\n') at++; if (at++ >= m->len) return 0; }
    *start = at;
    while (at < m->len && m->text[at] != '\n') at++;
    *end = at;
    return 1;
}

uint32_t nl_abi_version(void) { trap = 0; return 0x10004; }
int32_t nl_ctx_new(uint32_t major, uint32_t minor, uint64_t *out) { trap = 0; lost = 0; calls_after_trap = 0; *out = 0; if (major != 1 || minor > 4) return VERSION; *out = 1; return OK; }
int32_t nl_ctx_free(uint64_t c) {
    (void)c; trap = 0; lost = 0;
    for (int i = 0; i < MAX; i++) {
        if (bufs[i].used) { free(bufs[i].p); bufs[i].used = 0; live_buffers--; }
        if (!docs[i].used) continue;
        drop(&docs[i].now); drop(&docs[i].saved); drop(&docs[i].written); drop(&docs[i].begin);
        while (docs[i].undos) drop(&docs[i].undo[--docs[i].undos]);
        while (docs[i].redos) drop(&docs[i].redo[--docs[i].redos]);
        docs[i].used = 0;
    }
    return OK;
}
int32_t nl_ctx_last_error(uint64_t c, uint64_t *out) { (void)c; trap = 0; calls_after_trap += lost; *out = lost ? 0 : buffer(last_error, strlen(last_error)); return lost ? INTERNAL : OK; }

#define BUF(b) Buf *buf = b && b <= MAX && bufs[b - 1].used ? &bufs[b - 1] : NULL; if (!buf) return INVALID_HANDLE
int32_t nl_buf_len(uint64_t c, uint64_t b, uint64_t *out) { (void)c; *out = 0; ENTER; BUF(b); *out = buf->n; return OK; }
int32_t nl_buf_copy(uint64_t c, uint64_t b, uint8_t *dst, size_t n) { (void)c; ENTER; BUF(b); if (fail_copy || n < buf->n) return RANGE; memcpy(dst, buf->p, buf->n); return OK; }
int32_t nl_buf_free(uint64_t c, uint64_t b) { (void)c; ENTER; BUF(b); free(buf->p); buf->used = 0; live_buffers--; return OK; }

int32_t nl_doc_open_docx(uint64_t c, const uint8_t *bytes, size_t len, uint64_t *out) {
    (void)c; *out = 0; ENTER;
    if (len >= 7 && !memcmp(bytes, "CORRUPT", 7)) return fail(FORMAT, "The file is damaged.");
    if (len >= 9 && !memcmp(bytes, "ENCRYPTED", 9)) return fail(UNSUPPORTED, "The file is encrypted.");
    for (int i = 0; i < MAX; i++) if (!docs[i].used) {
        Model m = { malloc(len + 1), calloc(len + 1, 1), len };
        if (len) memcpy(m.text, bytes, len);
        m.text[len] = 0;
        docs[i] = (Doc){ .now = m, .used = 1 };
        docs[i].saved = copy(&m);
        *out = i + 1;
        return OK;
    }
    return INTERNAL;
}
int32_t nl_doc_new(uint64_t c, uint64_t *out) { return nl_doc_open_docx(c, (const uint8_t *)"", 0, out); }
int32_t nl_doc_save_docx(uint64_t c, uint64_t d, uint64_t *out) { (void)c; *out = 0; ENTER; DOC(d); if (doc->txn) return fail(TXN_STATE, "transaction open"); if (fail_save) return fail(INTERNAL, "The document could not be saved correctly, so no file was made."); drop(&doc->written); doc->written = copy(&doc->now); *out = buffer(doc->now.text, doc->now.len); return OK; }
int32_t nl_doc_mark_saved(uint64_t c, uint64_t d) { (void)c; ENTER; DOC(d); if (!doc->written.text) return fail(INVALID_ARG, "never saved"); drop(&doc->saved); doc->saved = copy(&doc->written); return OK; }
int32_t nl_doc_close(uint64_t c, uint64_t d) { (void)c; ENTER; DOC(d); doc->used = 0; return OK; }
int32_t nl_doc_is_dirty(uint64_t c, uint64_t d, uint32_t *out) { (void)c; *out = 0; ENTER; DOC(d); *out = !same(&doc->now, &doc->saved); return OK; }
int32_t nl_doc_paragraph_count(uint64_t c, uint64_t d, uint64_t *out) { (void)c; *out = 0; ENTER; DOC(d); *out = para_count(&doc->now); return OK; }
int32_t nl_doc_paragraph_text(uint64_t c, uint64_t d, uint64_t p, uint64_t *out) {
    (void)c; *out = 0; ENTER; DOC(d); size_t s, e;
    if (!para(&doc->now, p, &s, &e)) return fail(RANGE, "no such paragraph");
    *out = buffer(doc->now.text + s, e - s);
    return OK;
}
int32_t nl_doc_fidelity_report(uint64_t c, uint64_t d, uint64_t *out) {
    (void)c; *out = 0; ENTER; DOC(d);
    static const char plain[] = "{\"format\":\"docx\",\"level\":\"F1\",\"preserved_parts\":[],\"unsupported\":[],\"content_loss\":false}";
    static const char macro[] = "{\"format\":\"docx\",\"level\":\"F1\",\"preserved_parts\":[\"word/vbaProject.bin\"],\"unsupported\":[{\"construct\":\"vbaProject.bin\",\"count\":1,\"handling\":\"preserved-verbatim\",\"location\":\"word/vbaProject.bin\"}],\"content_loss\":false}";
    *out = strstr(doc->now.text, "MACRO") ? buffer(macro, sizeof macro - 1) : buffer(plain, sizeof plain - 1);
    return OK;
}

/* Extend marks U+0300..U+036F stick to the character before them; a word is a run of spaces or of other characters. */
static int breaks(const char *t, size_t s, size_t at, size_t e, uint32_t kind) {
    if (at == s || at == e) return 1;
    unsigned char a = t[at];
    if (!is_start(a) || a == 0xCC || a == 0xCD) return 0;
    return kind == 1 || (t[at] == ' ') != (t[at - 1] == ' ');
}
/* For word starts and ends a word is a run of ASCII letters and digits and of anything beyond ASCII. */
static int in_word(const char *t, size_t s, size_t i, size_t e) {
    if (i < s || i >= e) return 0;
    unsigned char c = t[i];
    return c >= 0x80 || (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z');
}
static int stops(const char *t, size_t s, size_t at, size_t e, uint32_t kind) {
    if (kind < 3) return breaks(t, s, at, e, kind);
    int before = at > s && in_word(t, s, at - 1, e), after = in_word(t, s, at, e);
    return at == s || at == e || (kind == 3 ? after && !before : before && !after);
}
int32_t nl_doc_boundary(uint64_t c, uint64_t d, uint64_t p, uint64_t at, uint32_t kind, uint32_t dir, uint64_t *out) {
    (void)c; *out = 0; ENTER; DOC(d); size_t s, e;
    if (!para(&doc->now, p, &s, &e) || at > e - s) return fail(RANGE, "offset outside the text");
    if (kind < 1 || kind > 4) return fail(INVALID_ARG, "no such boundary");
    size_t i = s + at;
    if (dir) { while (i < e && !stops(doc->now.text, s, ++i, e, kind)) {} }
    else { while (i > s && !stops(doc->now.text, s, --i, e, kind)) {} }
    *out = i - s;
    return OK;
}

int32_t nl_txn_begin(uint64_t c, uint64_t d, uint64_t *out) { (void)c; *out = 0; ENTER; DOC(d); if (doc->txn) return fail(TXN_STATE, "a transaction is already open"); doc->begin = copy(&doc->now); doc->txn = 1; *out = d; return OK; }
static int32_t too_long(void) { return fail(UNSUPPORTED, "The paragraph is too long for that: typing and formatting work up to 3 MiB. Split it or delete part of it. Nothing was changed."); }
int32_t nl_txn_insert_text(uint64_t c, uint64_t t, uint64_t p, uint64_t at, const uint8_t *text, size_t n) {
    (void)c; ENTER; TXN(t); size_t s, e;
    if (!para(&doc->now, p, &s, &e) || at > e - s || (at < e - s && !is_start(doc->now.text[s + at]))) return fail(RANGE, "offset is not a character boundary");
    for (size_t i = 0; i < n; i++) if (text[i] < 0x20 && text[i] != '\n' && text[i] != '\t' && text[i] != '\v') return fail(INVALID_ARG, "control character");
    /* The paragraphs this makes: the text before joins the first line, the text after the last. Only those that get text count. */
    for (size_t i = 0, before = at, line = 0;; i++) {
        if (i < n && text[i] != '\n') { line++; continue; }
        if (line && before + line + (i == n ? e - s - at : 0) > paragraph_limit) return too_long();
        if (i == n) break;
        before = line = 0;
    }
    Model *m = &doc->now; size_t i = s + at; uint8_t f = i > s ? m->fmt[i - 1] : 0;
    m->text = realloc(m->text, m->len + n + 1); m->fmt = realloc(m->fmt, m->len + n + 1);
    memmove(m->text + i + n, m->text + i, m->len - i + 1); memmove(m->fmt + i + n, m->fmt + i, m->len - i);
    memcpy(m->text + i, text, n); memset(m->fmt + i, f, n); m->len += n;
    return OK;
}
int32_t nl_txn_delete_text(uint64_t c, uint64_t t, uint64_t p, uint64_t at, uint64_t n) {
    (void)c; ENTER; TXN(t); deletes++; Model *m = &doc->now; size_t s, e;
    if (!para(m, p, &s, &e) || at > e - s || s + at + n > m->len) return fail(RANGE, "range outside the text");
    size_t i = s + at;
    memmove(m->text + i, m->text + i + n, m->len - i - n + 1); memmove(m->fmt + i, m->fmt + i + n, m->len - i - n);
    m->len -= n;
    return OK;
}
int32_t nl_txn_set_format(uint64_t c, uint64_t t, uint64_t p, uint64_t at, uint64_t n, uint32_t mask, uint32_t values) {
    (void)c; ENTER; TXN(t); size_t s, e;
    if (!para(&doc->now, p, &s, &e) || at + n > e - s) return fail(RANGE, "range outside the paragraph");
    if (e - s > paragraph_limit) return too_long();
    for (size_t i = s + at; i < s + at + n; i++) doc->now.fmt[i] = (uint8_t)((doc->now.fmt[i] & ~mask) | (values & mask));
    return OK;
}
int32_t nl_txn_commit(uint64_t c, uint64_t t) {
    (void)c; ENTER; TXN(t);
    doc->txn = 0;
    if (same(&doc->begin, &doc->now)) { drop(&doc->begin); return OK; }
    if (refuse_commit) {
        drop(&doc->now); doc->now = doc->begin; memset(&doc->begin, 0, sizeof(Model));
        return fail(UNSUPPORTED, "This change can't be saved correctly, so it was not made. Nothing was changed.");
    }
    if (doc->undos == DEPTH) { drop(&doc->undo[0]); memmove(doc->undo, doc->undo + 1, sizeof(Model) * --doc->undos); }
    doc->undo[doc->undos++] = doc->begin;
    memset(&doc->begin, 0, sizeof(Model));
    while (doc->redos) drop(&doc->redo[--doc->redos]);
    return OK;
}
int32_t nl_txn_abort(uint64_t c, uint64_t t) { (void)c; ENTER; stray_aborts += !t || t > MAX || !docs[t - 1].txn; TXN(t); drop(&doc->now); doc->now = doc->begin; memset(&doc->begin, 0, sizeof(Model)); doc->txn = 0; return OK; }
int32_t nl_doc_undo(uint64_t c, uint64_t d, uint32_t *out) { (void)c; *out = 0; ENTER; DOC(d); if (doc->txn) return fail(TXN_STATE, "transaction open"); if (doc->undos) { doc->redo[doc->redos++] = doc->now; doc->now = doc->undo[--doc->undos]; *out = 1; } return OK; }
int32_t nl_doc_redo(uint64_t c, uint64_t d, uint32_t *out) { (void)c; *out = 0; ENTER; DOC(d); if (doc->txn) return fail(TXN_STATE, "transaction open"); if (doc->redos) { doc->undo[doc->undos++] = doc->now; doc->now = doc->redo[--doc->redos]; *out = 1; } return OK; }

/* ---- Layout: fixed pitch, breaks after the last space that fits. A paragraph "[table]" adds a placeholder block. ---- */
typedef struct { char *p; size_t n, cap; } Out;
static void put(Out *o, const char *s, size_t n) { if (o->n + n > o->cap) o->p = realloc(o->p, o->cap = (o->cap + n) * 2); memcpy(o->p + o->n, s, n); o->n += n; }
#define PUTF(o, ...) do { char line[256]; put(o, line, (size_t)snprintf(line, sizeof line, __VA_ARGS__)); } while (0)
static void run(Out *o, const Model *m, size_t ps, size_t from, size_t to, int *x) {
    /* An empty line shows the format that text typed there gets. */
    uint8_t f = from < to ? m->fmt[from] : from ? m->fmt[from - 1] : 0; int chars = 0;
    for (size_t i = from; i < to; i++) chars += is_start(m->text[i]);
    PUTF(o, "{\"x\":%d,\"w\":%d,\"text\":\"", *x, chars * ADVANCE);
    for (size_t i = from; i < to; i++) if (m->text[i] == '\t') put(o, "\\t", 2); else { if (m->text[i] == '"' || m->text[i] == '\\') put(o, "\\", 1); put(o, m->text + i, 1); }
    PUTF(o, "\",\"byte_start\":%zu,\"font\":\"Carlito\",\"size\":11000,\"b\":%d,\"i\":%d,\"u\":%d,\"advances\":[", from - ps, f & 1, f >> 1 & 1, f >> 2 & 1);
    for (int i = 0; i < chars; i++) PUTF(o, i ? ",%d" : "%d", ADVANCE);
    put(o, "]}", 2);
    *x += chars * ADVANCE;
}
static int32_t layout(uint64_t d, uint32_t width, uint64_t from_y, uint64_t to_y, int ranged, uint64_t *out) {
    DOC(d);
    if (!width) width = 612000;
    if (width < 36000) return fail(RANGE, "page too narrow");
    const Model *m = &doc->now; Out o = {0}, blocks = {0};
    int fit = ((int)width - 2 * MARGIN) / ADVANCE, pages = 1; long y = MARGIN; size_t s, e;
    put(&o, "\"lines\":[", 9);
    for (uint64_t p = 0; para(m, p, &s, &e); p++) {
        size_t at = s;
        for (int more = 1; more;) {
            size_t end = at, space = 0; int n = 0, soft = 0;
            while (end < e && m->text[end] != '\v') { if (is_start(m->text[end]) && m->text[end] != ' ' && n >= fit) break; n += is_start(m->text[end]); if (m->text[end++] == ' ') space = end; }
            if (end < e && m->text[end] == '\v') soft = 1; else if (end < e && space) end = space;
            if (y + LINE_H > (long)pages * PAGE_H - MARGIN) y = (long)pages++ * PAGE_H + MARGIN;
            size_t mark = o.n;
            if (o.n > 9) put(&o, ",", 1);
            PUTF(&o, "{\"para\":%d,\"y\":%ld,\"baseline\":%ld,\"h\":%d,\"soft_break_after\":%s,\"runs\":[", (int)p, y, y + ASCENT, LINE_H, soft ? "true" : "false");
            y += LINE_H;
            int x = MARGIN; size_t from = at;
            do { size_t to = from; while (to < end && m->fmt[to] == m->fmt[from]) to++; if (from != at) put(&o, ",", 1); run(&o, m, s, from, to, &x); from = to; } while (from < end);
            put(&o, "]}", 2);
            if ((uint64_t)y <= from_y || (uint64_t)(y - LINE_H) >= to_y) o.n = mark;
            at = end + soft;
            more = at < e || soft;
        }
        if (e - s == 7 && !memcmp(m->text + s, "[table]", 7)) {
            size_t mark = blocks.n;
            if (blocks.n) put(&blocks, ",", 1);
            PUTF(&blocks, "{\"kind\":\"table\",\"para_after\":%d,\"y\":%ld,\"h\":24000,\"label\":\"Table (3×2) — not editable in this version\"}", (int)p, y);
            y += 24000;
            if ((uint64_t)y <= from_y || (uint64_t)(y - 24000) >= to_y) blocks.n = mark;
        }
    }
    put(&o, "],\"blocks\":[", 12); if (blocks.n) put(&o, blocks.p, blocks.n); put(&o, "]}", 2);
    Out all = {0}; PUTF(&all, "{\"v\":1,\"page\":{\"w\":%u,\"h\":%d,\"margin\":%d,\"margins\":{\"top\":%d,\"right\":%d,\"bottom\":%d,\"left\":%d}},\"pages\":%d,", width, PAGE_H, MARGIN, MARGIN, MARGIN, MARGIN, MARGIN, pages);
    if (ranged) PUTF(&all, "\"total_h\":%ld,\"rev\":1,", (long)pages * PAGE_H);
    put(&all, o.p, o.n);
    *out = buffer(all.p, all.n);
    free(o.p); free(blocks.p); free(all.p);
    return OK;
}
int32_t nl_doc_layout(uint64_t c, uint64_t d, uint32_t width, uint64_t *out) { (void)c; *out = 0; ENTER; whole_layouts++; if (refuse_whole) return fail(UNSUPPORTED, "too long for one reply"); return layout(d, width, 0, UINT64_MAX, 0, out); }
int32_t nl_doc_layout_range(uint64_t c, uint64_t d, uint32_t width, uint64_t from, uint64_t to, uint64_t *out) {
    (void)c; *out = 0; ENTER;
    return from > to ? fail(INVALID_ARG, "empty range") : layout(d, width, from, to, 1, out);
}

/* Copied from the real core's reply so that the schema is the same. */
int32_t nl_command_list(uint64_t c, uint64_t *out) {
    (void)c; *out = 0; ENTER;
#define CMD(id, label, key) "{\"id\":\"" id "\",\"label\":\"" label "\",\"shortcut\":{\"default\":\"" key "\",\"apple\":\"\"},\"owner\":\"core\"}"
    static const char json[] = "{\"v\":1,\"commands\":["
        CMD("file.new", "New", "Ctrl+N") "," CMD("file.open", "Open", "Ctrl+O") "," CMD("file.save", "Save", "Ctrl+S") ","
        CMD("file.save_as", "Save As", "F12") "," CMD("file.close", "Close", "Ctrl+W") "," CMD("edit.undo", "Undo", "Ctrl+Z") ","
        CMD("edit.redo", "Redo", "Ctrl+Y") "," CMD("edit.cut", "Cut", "Ctrl+X") "," CMD("edit.copy", "Copy", "Ctrl+C") ","
        CMD("edit.paste", "Paste", "Ctrl+V") "," CMD("edit.select_all", "Select All", "Ctrl+A") "," CMD("format.bold", "Bold", "Ctrl+B") ","
        CMD("format.italic", "Italic", "Ctrl+I") "," CMD("format.underline", "Underline", "Ctrl+U") "]}";
    *out = buffer(json, sizeof json - 1);
    return OK;
}
