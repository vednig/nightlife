/* Seeded random API sequences: contexts, documents, transactions and buffers, with stale, foreign and
 * made-up handles, bad offsets, bad UTF-8 and damaged files mixed in.
 * usage: fuzz_api <corpus dir> [ops] [seed]
 *
 * Checked on every call: no trap, and the status is one the contract allows for that handle state.
 * Checked along the way: paragraph text is valid UTF-8, abort and undo restore the text exactly,
 * two saves in a row are identical, and a saved document reopens with the same text. Main parts with
 * rearranged XML that still open must survive edits and a save too.
 * The heap must not grow over many cycles; built with -DNL_LEAK it leaks a byte per save to prove that. */
#include "nightlife.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#if defined(__APPLE__)
#include <mach/mach.h>
#include <malloc/malloc.h>
#endif
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#include <sanitizer/allocator_interface.h>
#define LIVE_BYTES() __sanitizer_get_current_allocated_bytes()
#endif
#endif

#define MAX 12

static uint64_t rng, seed0, op_no, calls;
static uint64_t counts[16];

static uint64_t rnd(void) { /* splitmix64 */
    uint64_t z = (rng += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
static uint64_t below(uint64_t n) { return n ? rnd() % n : 0; }

static void die(const char *what, int32_t st) {
    printf("FUZZ FAILURE seed=%llu op=%llu: %s (status %d, trap %d: %s)\n", (unsigned long long)seed0,
           (unsigned long long)op_no, what, st, blood_last_trap_code(),
           blood_last_trap_code() ? blood_last_trap_msg() : "-");
    exit(1);
}

/* allowed is a bit set of statuses. */
#define S(code) (1u << (code))
static int32_t check(int32_t raw, uint32_t allowed, const char *what) {
    int32_t st = nl_check(raw);
    calls++;
    if (st < 0 || st > 11 || !(allowed & S(st))) die(what, st);
    counts[st]++;
    return st;
}
#define CALL(allowed, call) check(call, allowed, #call)
#define MUST(cond, what) do { if (!(cond)) die(what, 0); } while (0)

typedef struct { uint64_t h, txn; } Doc;
typedef struct {
    uint64_t h;
    Doc docs[MAX];
    int ndocs;
    uint64_t bufs[MAX];
    int nbufs;
} Ctx;
static Ctx ctxs[3];

static uint64_t dead[256]; /* handles that were freed, any kind, any context */
static uint32_t ndead;
static void bury(uint64_t h) { dead[ndead++ % 256] = h; }

typedef struct { uint8_t *d; size_t n; int good; } File;
static File files[64];
static int nfiles;

static void load(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) { printf("no corpus at %s\n", dir); exit(2); }
    char names[64][256];
    for (struct dirent *e; (e = readdir(d)) && nfiles < 64;)
        if (e->d_name[0] != '.') snprintf(names[nfiles++], 256, "%s", e->d_name);
    closedir(d);
    qsort(names, nfiles, 256, (int (*)(const void *, const void *))strcmp); /* same order everywhere */
    for (int i = 0; i < nfiles; i++) {
        char p[4096];
        snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        FILE *f = fopen(p, "rb");
        if (!f) exit(2);
        fseek(f, 0, SEEK_END);
        files[i].n = (size_t)ftell(f);
        rewind(f);
        files[i].d = malloc(files[i].n);
        if (fread(files[i].d, 1, files[i].n, f) != files[i].n) exit(2);
        fclose(f);
        files[i].good = names[i][0] != '9';
    }
}

static int utf8_ok(const uint8_t *s, size_t n) {
    for (size_t i = 0; i < n;) {
        uint8_t c = s[i];
        int k = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (k < 0 || i + k >= n) return 0;
        for (int j = 1; j <= k; j++) if ((s[i + j] & 0xC0) != 0x80) return 0;
        i += k + 1;
    }
    return 1;
}

/* Copy a buffer out into an exactly sized malloc block, so ASan sees any overrun; free the handle. */
static uint8_t *take(uint64_t ctx, uint64_t buf, uint64_t *n) {
    CALL(S(0), nl_buf_len(ctx, buf, n));
    uint8_t *p = malloc(*n ? *n : 1);
    if (*n) CALL(S(7), nl_buf_copy(ctx, buf, p, *n - 1));
    CALL(S(0), nl_buf_copy(ctx, buf, p, *n));
    CALL(S(0), nl_buf_free(ctx, buf));
    bury(buf);
    return p;
}

/* From a random place in p, walk the boundaries both ways: always on, never into a character. */
static void walk(uint64_t ctx, uint64_t doc, uint64_t para, const uint8_t *p, uint64_t len) {
    uint32_t kind = 1 + (uint32_t)below(4);
    uint64_t at = below(len + 1), next = 0;
    if (at < len && (p[at] & 0xC0) == 0x80) {
        CALL(S(7), nl_doc_boundary(ctx, doc, para, at, kind, 1, &next));
        return;
    }
    for (int k = 0; k < 8; k++) {
        uint32_t dir = k < 5;
        CALL(S(0), nl_doc_boundary(ctx, doc, para, at, kind, dir, &next));
        MUST(next <= len && (next == len || (p[next] & 0xC0) != 0x80), "boundary inside a character");
        MUST(dir ? next > at || at == len : next < at || at == 0, "boundary does not move");
        at = next;
    }
}

/* Hash of all paragraph texts. */
static uint64_t text_hash(uint64_t ctx, uint64_t doc) {
    uint64_t n = 0, h = 1469598103934665603ULL;
    CALL(S(0), nl_doc_paragraph_count(ctx, doc, &n));
    MUST(n >= 1, "document without paragraphs");
    for (uint64_t i = 0; i < n; i++) {
        uint64_t b = 0, len = 0;
        CALL(S(0), nl_doc_paragraph_text(ctx, doc, i, &b));
        uint8_t *p = take(ctx, b, &len);
        MUST(utf8_ok(p, len), "paragraph text is not UTF-8");
        if (!below(8)) walk(ctx, doc, i, p, len);
        for (uint64_t k = 0; k < len; k++) h = (h ^ p[k]) * 1099511628211ULL;
        h = (h ^ 0x100) * 1099511628211ULL;
        free(p);
    }
    return h;
}

/* A handle that must be refused as a document/buffer/transaction of this context. */
static uint64_t bad_handle(Ctx *c) {
    switch (below(4)) {
    case 0: return rnd();
    case 1: return below(3) ? below(1000) : UINT64_MAX;
    case 2: return ndead ? dead[below(ndead < 256 ? ndead : 256)] : 0;
    default: return c->h;
    }
}

static const char *const SNIPPETS[] = {"a", "word ", "\xc3\xa9", "\xf0\x9f\x8c\x99", "\n", "two\nlines", "\t", "<&>\"'",
                                       "\r\n", "  ", "\xe2\x80\x8f\xd7\xa9", "e\xcc\x81", "\x0b", "]]>", "longer text to wrap "};
static const char *const BAD_TEXT[] = {"\xff", "\xc3", "\xed\xa0\x80", "\xc0\x80", "\xf5\x80\x80\x80", "\x01", "a\x1f"};

/* An edit is only refused where a content control does not allow it, and the message says so. */
static void edited(uint64_t c, int32_t st) {
    char why[256] = {0};
    uint64_t buf = 0, len = 0;
    if (st != 5) return;
    CALL(S(0), nl_ctx_last_error(c, &buf));
    CALL(S(0), nl_buf_len(c, buf, &len));
    MUST(len < sizeof why, "a long message");
    CALL(S(0), nl_buf_copy(c, buf, (uint8_t *)why, sizeof why));
    CALL(S(0), nl_buf_free(c, buf));
    MUST(strstr(why, "locked or linked to other data") != NULL, "an edit is refused for another reason");
}

static void edit(uint64_t c, uint64_t txn, uint64_t doc) {
    uint64_t n = 0, buf = 0, len = 0;
    CALL(S(0), nl_doc_paragraph_count(c, doc, &n));
    uint64_t p = below(20) ? below(n) : n + below(3);
    uint64_t off = below(60), cnt = below(30);
    if (p < n) {
        CALL(S(0), nl_doc_paragraph_text(c, doc, p, &buf));
        CALL(S(0), nl_buf_len(c, buf, &len));
        CALL(S(0), nl_buf_free(c, buf));
        if (below(10)) { off = below(len + 1); cnt = below(len - off + (below(4) ? 1 : 3)); }
    }
    if (!below(50)) off = UINT64_MAX - below(3);
    if (!below(50)) cnt = UINT64_MAX - below(3);
    switch (below(8)) {
    case 0: {
        const char *s = BAD_TEXT[below(7)];
        /* Which check comes first is not specified, so a bad offset may win. */
        CALL(S(2) | S(3) | S(7), nl_txn_insert_text(c, txn, p, off, (const uint8_t *)s, strlen(s)));
        break;
    }
    case 1: case 2: case 3: {
        const char *s = SNIPPETS[below(15)];
        size_t k = strlen(s);
        uint8_t *copy = malloc(k); /* exact size: an over-read is visible to ASan */
        memcpy(copy, s, k);
        edited(c, CALL(S(0) | S(5) | S(7), nl_txn_insert_text(c, txn, p, off, copy, k)));
        free(copy);
        break;
    }
    case 4: case 5: edited(c, CALL(S(0) | S(5) | S(7), nl_txn_delete_text(c, txn, p, off, cnt))); break;
    default: {
        uint32_t mask = (uint32_t)below(9);
        edited(c, CALL(S(0) | S(5) | S(7) | (mask > 7 ? S(2) : 0), nl_txn_set_format(c, txn, p, off, cnt, mask, (uint32_t)below(8))));
    }
    }
}

static void add_doc(Ctx *c, uint64_t h) {
    MUST(h != 0, "null document handle");
    if (c->ndocs == MAX) {
        CALL(S(0), nl_doc_close(c->h, h));
        bury(h);
    } else {
        c->docs[c->ndocs++] = (Doc){h, 0};
    }
}

static void close_doc(Ctx *c, int i) {
    CALL(S(0), nl_doc_close(c->h, c->docs[i].h));
    if (c->docs[i].txn) CALL(S(6), nl_txn_commit(c->h, c->docs[i].txn));
    bury(c->docs[i].h);
    c->docs[i] = c->docs[--c->ndocs];
}

static void refuse(Ctx *c) {
    uint64_t h = bad_handle(c), out = 0;
    uint32_t flag = 0;
    uint8_t byte = 'x';
    const uint32_t bad = S(1), closed = S(1) | S(6);
    switch (below(20)) {
    case 0: CALL(bad, nl_buf_len(c->h, h, &out)); break;
    case 1: CALL(bad, nl_buf_copy(c->h, h, &byte, 1)); break;
    case 2: CALL(bad, nl_buf_free(c->h, h)); break;
    case 3: CALL(bad, nl_doc_close(c->h, h)); break;
    case 4: CALL(bad, nl_doc_paragraph_count(c->h, h, &out)); break;
    case 5: CALL(bad, nl_doc_paragraph_text(c->h, h, 0, &out)); break;
    case 6: CALL(bad, nl_doc_save_docx(c->h, h, &out)); break;
    case 7: CALL(bad, nl_doc_layout(c->h, h, 612000, &out)); break;
    case 8: CALL(bad, nl_doc_fidelity_report(c->h, h, &out)); break;
    case 9: CALL(bad, nl_doc_is_dirty(c->h, h, &flag)); break;
    case 10: CALL(bad, nl_txn_begin(c->h, h, &out)); break;
    case 11: CALL(bad, nl_doc_undo(c->h, h, &flag)); break;
    case 12: CALL(closed, nl_txn_commit(c->h, h)); break;
    case 13: CALL(closed, nl_txn_abort(c->h, h)); break;
    case 14: CALL(closed, nl_txn_insert_text(c->h, h, 0, 0, &byte, 1)); break;
    case 15: CALL(closed, nl_txn_delete_text(c->h, h, 0, 0, 1)); break;
    case 16: CALL(bad, nl_doc_mark_saved(c->h, h)); break;
    case 17: CALL(bad, nl_doc_boundary(c->h, h, 0, 0, 1, 1, &out)); break;
    case 18: CALL(bad, nl_doc_layout_range(c->h, h, 0, 0, 1, &out)); break;
    default:
        /* As a context: never one of the live ones. */
        if (h == ctxs[0].h || h == ctxs[1].h || h == ctxs[2].h) h = 0;
        CALL(bad, nl_doc_new(h, &out));
        CALL(bad, nl_ctx_free(h));
    }
    MUST(out == 0, "out-parameter set on failure");
}

static void open_file(Ctx *c) {
    File *f = &files[below(nfiles)];
    uint64_t h = 0;
    if (below(3)) {
        if (CALL(f->good ? S(0) : S(4) | S(5), nl_doc_open_docx(c->h, f->d, f->n, &h)) == 0) add_doc(c, h);
        return;
    }
    /* Damaged: flipped bytes and/or cut short. Any verdict but a trap is fine. */
    size_t n = below(3) ? f->n : below(f->n + 1);
    uint8_t *d = malloc(n ? n : 1);
    memcpy(d, f->d, n);
    for (uint64_t k = 1 + below(6); n && k; k--) d[below(n)] ^= (uint8_t)(1u << below(8));
    if (CALL(S(0) | S(4) | S(5), nl_doc_open_docx(c->h, d, n, &h)) == 0) add_doc(c, h);
    free(d);
}

/* ---- Main parts with rearranged XML ---- */

static uint32_t le(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
static void put(uint8_t *p, uint32_t v, int n) { for (; n--; v >>= 8) *p++ = (uint8_t)v; }

typedef struct { char *s; size_t n, cap; } Text;
static void add(Text *t, const char *s, size_t n) {
    if (t->n + n > t->cap) t->s = realloc(t->s, t->cap = 2 * (t->n + n) + 64);
    memcpy(t->s + t->n, s, n);
    t->n += n;
}

static const char MAIN[] = "word/document.xml";

/* The central directory record of the main part, or NULL. */
static const uint8_t *main_record(const File *f) {
    const uint8_t *end = f->d + f->n - 22;
    while (end > f->d && le(end, 4) != 0x06054b50) end--;
    const uint8_t *p = f->d + le(end + 16, 4);
    for (uint32_t k = le(end + 10, 2); k; k--, p += 46 + le(p + 28, 2) + le(p + 30, 2) + le(p + 32, 2))
        if (le(p + 28, 2) == sizeof MAIN - 1 && !memcmp(p + 46, MAIN, sizeof MAIN - 1)) return p;
    return NULL;
}

static Text main_xml(const File *f, const uint8_t *rec) {
    const uint8_t *local = f->d + le(rec + 42, 4);
    const uint8_t *data = local + 30 + le(local + 26, 2) + le(local + 28, 2);
    Text t = {malloc(le(rec + 24, 4) + 1), le(rec + 24, 4), le(rec + 24, 4) + 1};
    if (le(rec + 10, 2) == 0) { memcpy(t.s, data, t.n); return t; }
    z_stream z = {0};
    z.next_in = (Bytef *)(uintptr_t)data;
    z.avail_in = le(rec + 20, 4);
    z.next_out = (Bytef *)t.s;
    z.avail_out = (uInt)t.n;
    MUST(inflateInit2(&z, -15) == Z_OK && inflate(&z, Z_FINISH) == Z_STREAM_END, "corpus file does not inflate");
    inflateEnd(&z);
    return t;
}

/* The package with another main part, stored: every other entry is copied as it is. */
static Text repack(const File *f, const uint8_t *rec, Text xml) {
    Text out = {0}, dir = {0};
    const uint8_t *end = f->d + f->n - 22;
    while (le(end, 4) != 0x06054b50) end--;
    const uint8_t *p = f->d + le(end + 16, 4);
    uint32_t count = le(end + 10, 2);
    for (uint32_t k = count; k; k--) {
        size_t size = 46 + le(p + 28, 2) + le(p + 30, 2) + le(p + 32, 2);
        const uint8_t *local = f->d + le(p + 42, 4);
        size_t head = 30 + le(local + 26, 2) + le(local + 28, 2);
        size_t at = out.n, d = dir.n;
        add(&dir, (const char *)p, size);
        add(&out, (const char *)local, head);
        if (p == rec) add(&out, xml.s, xml.n); else add(&out, (const char *)local + head, le(p + 20, 4));
        uint8_t *r = (uint8_t *)dir.s + d, *l = (uint8_t *)out.s + at;
        put(r + 42, (uint32_t)at, 4);
        if (p == rec) {
            uint32_t crc = (uint32_t)crc32(0, (const Bytef *)xml.s, (uInt)xml.n);
            put(r + 10, 0, 2); put(r + 16, crc, 4); put(r + 20, (uint32_t)xml.n, 4); put(r + 24, (uint32_t)xml.n, 4);
            put(l + 8, 0, 2); put(l + 14, crc, 4); put(l + 18, (uint32_t)xml.n, 4); put(l + 22, (uint32_t)xml.n, 4);
        }
        p += size;
    }
    uint8_t tail[22];
    memcpy(tail, end, 22);
    put(tail + 12, (uint32_t)dir.n, 4);
    put(tail + 16, (uint32_t)out.n, 4);
    put(tail + 20, 0, 2);
    add(&out, dir.s, dir.n);
    add(&out, (const char *)tail, 22);
    free(dir.s);
    return out;
}

static const char *const MARKUP[] = {
    "<w:r><w:t>new</w:t></w:r>", "<w:p/>", "<w:p><w:r><w:t xml:space=\"preserve\"> x </w:t></w:r></w:p>", "<w:r><w:br w:type=\"page\"/></w:r>",
    "<w:ins w:id=\"7\"><w:r><w:t>ins</w:t></w:r></w:ins>", "<w:del w:id=\"8\"><w:r><w:delText>gone</w:delText></w:r></w:del>",
    "<w:sdt><w:sdtPr><w:id w:val=\"5\"/></w:sdtPr><w:sdtContent><w:r><w:t>sdt</w:t></w:r></w:sdtContent></w:sdt>",
    "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r>", "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>", "<z:a xmlns:z=\"urn:z\" z:b=\"1>2\"/>",
    "<w:p xmlns:z=\"urn:1\" z:p=\"1\"><w:pPr><z:pp/><w:rPr><z:m/></w:rPr></w:pPr><w:r z:r=\"1\"><w:rPr><z:n/></w:rPr><w:t>one</w:t></w:r><z:o/></w:p>",
    "<w:p xmlns:z=\"urn:2\" z:p=\"2\"><z:o/><w:hyperlink xmlns:z=\"urn:3\"><w:r z:r=\"3\"><w:t>three</w:t></w:r></w:hyperlink><w:r z:r=\"2\"><w:t>two</w:t></w:r></w:p>",
    "<w:p xmlns=\"urn:d\"><o/><w:r><w:t>d</w:t></w:r></w:p>",
    "<w:r xmlns:q=\"urn:q\" q:c=\"&lt;\"><w:t>q</w:t></w:r>", "<w:tab/>", "<w:t>bare</w:t>", "<![CDATA[<raw>]]>", "<!-- <w:p> -->", "<?pi x?>",
    "&amp;&#x41;&#128169;", "stray text", "<w:pPr><w:pageBreakBefore/><w:sectPr/></w:pPr>", "<w:rPr><w:b/><w:i w:val=\"0\"/><w:u w:val=\"none\"/></w:rPr>",
    "<w:tbl><w:tr><w:tc><w:p/></w:tc></w:tr></w:tbl>", "<w:hyperlink><w:r><w:t>link</w:t></w:r></w:hyperlink>", "<w:bookmarkStart w:id=\"1\"/>",
    "<w:sectPr><w:pgSz w:w=\"1\" w:h=\"99999999\"/><w:pgMar w:left=\"-5\" w:top=\"40000\"/></w:sectPr>", "<w:r><w:cr/><w:noBreakHyphen/><w:sym/></w:r>"};
static const char *const ATTRIBUTES[] = {" w:val=\"0\"", " xmlns:w2=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"",
    " xmlns:z=\"urn:z\"", " xml:space=\"preserve\"", " w:rsidR=\"00AA\"", " a='\"'", " xmlns=\"urn:other\"", " w:type=\"page\""};

/* Offsets of `<` of random tags; an element is found by counting tags of any name. */
static size_t tag_at(const Text *t, size_t from) { while (from < t->n && t->s[from] != '<') from++; return from; }
static size_t tag_end(const Text *t, size_t at) { while (at < t->n && t->s[at] != '>') at++; return at < t->n ? at + 1 : at; }
static size_t element_end(const Text *t, size_t at) {
    int depth = 0;
    while (at < t->n) {
        size_t e = tag_end(t, at);
        if (t->s[at + 1] == '/') depth--; else if (t->s[e - 2] != '/' && t->s[at + 1] != '!' && t->s[at + 1] != '?') depth++;
        if (depth <= 0) return e;
        at = tag_at(t, e);
    }
    return t->n;
}
static void splice(Text *t, size_t at, size_t cut, const char *s, size_t n) {
    Text out = {0};
    add(&out, t->s, at);
    add(&out, s, n);
    add(&out, t->s + at + cut, t->n - at - cut);
    free(t->s);
    *t = out;
}

static uint64_t rearranged, rearranged_open;

static void mutate_xml(Text *t) {
    const char *body = memmem(t->s, t->n, "body", 4);
    size_t base = body ? (size_t)(body - t->s) + 5 : 0;
    size_t a = tag_at(t, base + below(t->n - base)), e = a < t->n ? element_end(t, a) : a;
    if (a >= t->n || (t->s[a + 1] == '/' && below(4))) return;
    switch (below(6)) {
    case 0: splice(t, a, e - a, "", 0); break;                       /* drop an element */
    case 1: {                                                        /* copy it somewhere else */
        char *copy = malloc(e - a + 1);
        memcpy(copy, t->s + a, e - a);
        splice(t, tag_at(t, base + below(t->n - base)), 0, copy, e - a);
        free(copy);
        break;
    }
    case 2: case 3: { const char *m = MARKUP[below(sizeof MARKUP / sizeof *MARKUP)]; splice(t, a, 0, m, strlen(m)); break; }
    case 4: {                                                        /* one more attribute */
        size_t k = a + 1;
        while (k < t->n && !strchr(" />", t->s[k])) k++;
        const char *m = ATTRIBUTES[below(sizeof ATTRIBUTES / sizeof *ATTRIBUTES)];
        if (t->s[a + 1] != '/') splice(t, k, 0, m, strlen(m));
        break;
    }
    default: splice(t, a, tag_end(t, a) - a, "", 0);                 /* drop only the tag */
    }
}

static void open_rearranged(Ctx *c) {
    const File *f = &files[below(nfiles)];
    if (!f->good) return;
    const uint8_t *rec = main_record(f);
    MUST(rec != NULL, "corpus file without a main part");
    Text xml = main_xml(f, rec);
    for (uint64_t k = 1 + below(5); k; k--) mutate_xml(&xml);
    Text file = repack(f, rec, xml);
    uint64_t h = 0, txn = 0, buf = 0, n = 0, again = 0;
    rearranged++;
    if (CALL(S(0) | S(4) | S(5), nl_doc_open_docx(c->h, (uint8_t *)file.s, file.n, &h)) == 0) {
        rearranged_open++;
        CALL(S(0), nl_txn_begin(c->h, h, &txn));
        for (int k = 0; k < 3; k++) edit(c->h, txn, h);
        CALL(S(0), nl_txn_commit(c->h, txn));
        bury(txn);
        /* NL_E_INTERNAL here means that the core would have written a file it cannot read. */
        int32_t st = nl_check(nl_doc_save_docx(c->h, h, &buf));
        if (st) {
            FILE *w = fopen("fuzz_failure.docx", "wb");
            if (w) { fwrite(file.s, 1, file.n, w); fclose(w); }
            die("save of a rearranged file (kept as fuzz_failure.docx)", st);
        }
        uint8_t *a = take(c->h, buf, &n);
        CALL(S(0), nl_doc_open_docx(c->h, a, n, &again));
        MUST(text_hash(c->h, h) == text_hash(c->h, again), "rearranged file reopens with other text");
        free(a);
        CALL(S(0), nl_doc_close(c->h, again));
        bury(again);
        add_doc(c, h);
    }
    free(file.s);
    free(xml.s);
}

static void with_doc(Ctx *c, Doc *d) {
    uint64_t buf = 0, n = 0, m = 0, h = 0;
    uint32_t flag = 9, did = 9;
    const uint32_t open = d->txn ? S(6) : S(0);
    switch (below(12)) {
    case 0: case 1: case 2:
        if (!d->txn) {
            CALL(S(0), nl_txn_begin(c->h, d->h, &d->txn));
        } else {
            CALL(S(6), nl_txn_begin(c->h, d->h, &h));
            CALL(S(0), nl_txn_commit(c->h, d->txn));
            CALL(S(6), nl_txn_commit(c->h, d->txn));
            bury(d->txn);
            d->txn = 0;
        }
        break;
    case 3:
        if (d->txn) {
            CALL(S(0), nl_txn_abort(c->h, d->txn));
            bury(d->txn);
            d->txn = 0;
        }
        break;
    case 4: { /* A transaction that is aborted, or committed and undone, leaves no trace. */
        if (d->txn) break;
        uint64_t before = text_hash(c->h, d->h), txn = 0;
        CALL(S(0), nl_txn_begin(c->h, d->h, &txn));
        for (uint64_t k = below(6); k; k--) edit(c->h, txn, d->h);
        if (below(2)) {
            CALL(S(0), nl_txn_abort(c->h, txn));
        } else {
            uint64_t after = text_hash(c->h, d->h);
            CALL(S(0), nl_txn_commit(c->h, txn));
            if (after != before) {
                CALL(S(0), nl_doc_undo(c->h, d->h, &did));
                MUST(did == 1, "nothing to undo after a change");
                MUST(text_hash(c->h, d->h) == before, "undo did not restore the text");
                CALL(S(0), nl_doc_redo(c->h, d->h, &did));
                MUST(did == 1 && text_hash(c->h, d->h) == after, "redo did not restore the text");
                CALL(S(0), nl_doc_undo(c->h, d->h, &did));
            } else {
                before = after;
            }
        }
        bury(txn);
        MUST(text_hash(c->h, d->h) == before, "abort or undo left a trace");
        break;
    }
    case 5: CALL(open, nl_doc_undo(c->h, d->h, &did)); break;
    case 6: CALL(open, nl_doc_redo(c->h, d->h, &did)); break;
    case 7:
        if (below(2)) { /* the kept layout, with its edits, against a full one */
            uint64_t from = below(3) ? 0 : rnd() >> below(64), to = from + (rnd() >> (1 + below(63)));
            if (from > to) CALL(S(2), nl_doc_layout_range(c->h, d->h, 0, from, to, &h));
            CALL(S(0), nl_doc_layout_range(c->h, d->h, 0, 0, UINT64_MAX, &h));
            char *all = (char *)take(c->h, h, &n);
            CALL(S(0), nl_doc_layout(c->h, d->h, 0, &h));
            char *full = (char *)take(c->h, h, &m);
            char *x = memmem(all, n, "\"lines\":", 8), *y = memmem(full, m, "\"lines\":", 8);
            MUST(x && y && n - (x - all) == m - (y - full) && !memcmp(x, y, m - (y - full)), "kept layout differs from the full one");
            free(all);
            free(full);
            break;
        }
        if (CALL(S(0) | S(7), nl_doc_layout(c->h, d->h, below(8) ? 100000 + (uint32_t)below(600000) : (uint32_t)rnd(),
                                            &buf)) == 0) {
            uint8_t *p = take(c->h, buf, &n);
            MUST(n > 2 && p[0] == '{' && p[n - 1] == '}' && utf8_ok(p, n), "layout is not a JSON object");
            free(p);
        }
        break;
    case 8:
        CALL(S(0), nl_doc_fidelity_report(c->h, d->h, &buf));
        if (c->nbufs < MAX) c->bufs[c->nbufs++] = buf;
        else free(take(c->h, buf, &n));
        break;
    case 9: {
        if (CALL(open, nl_doc_save_docx(c->h, d->h, &buf)) != 0) break;
        uint8_t *a = take(c->h, buf, &n);
        CALL(S(0), nl_doc_save_docx(c->h, d->h, &buf));
        uint8_t *b = take(c->h, buf, &m);
        MUST(n == m && memcmp(a, b, n) == 0, "two saves differ");
        uint32_t was = 9;
        CALL(S(0), nl_doc_is_dirty(c->h, d->h, &was));
        if (below(2)) {
            CALL(S(0), nl_doc_mark_saved(c->h, d->h));
            CALL(S(0), nl_doc_is_dirty(c->h, d->h, &flag));
            MUST(flag == 0, "dirty after mark_saved");
        }
        CALL(S(0), nl_doc_open_docx(c->h, a, n, &h));
        MUST(text_hash(c->h, h) == text_hash(c->h, d->h), "saved file reopens with other text");
        add_doc(c, h);
        free(a);
        free(b);
        break;
    }
    default:
        if (d->txn) for (uint64_t k = 1 + below(4); k; k--) edit(c->h, d->txn, d->h);
        else (void)text_hash(c->h, d->h);
    }
}

static void step(void) {
    Ctx *c = &ctxs[below(3)];
    uint64_t h = 0, n = 0;
    if (!c->h) {
        CALL(S(0), nl_ctx_new(1, 0, &c->h));
        MUST(c->h != 0, "null context handle");
        c->ndocs = c->nbufs = 0;
        return;
    }
    uint64_t r = below(100);
    if (r < 60 && c->ndocs) {
        with_doc(c, &c->docs[below(c->ndocs)]);
    } else if (r < 70) {
        refuse(c);
    } else if (r < 73) {
        open_file(c);
    } else if (r < 76) {
        open_rearranged(c);
    } else if (r < 80) {
        CALL(S(0), nl_doc_new(c->h, &h));
        add_doc(c, h);
    } else if (r < 90 && c->ndocs) {
        close_doc(c, (int)below(c->ndocs));
    } else if (r < 95) {
        if (c->nbufs && below(2)) {
            free(take(c->h, c->bufs[--c->nbufs], &n));
        } else {
            CALL(S(0), below(2) ? nl_command_list(c->h, &h) : nl_ctx_last_error(c->h, &h));
            if (c->nbufs < MAX) c->bufs[c->nbufs++] = h;
            else free(take(c->h, h, &n));
        }
    } else if (r < 96) { /* with everything still open in it */
        CALL(S(0), nl_ctx_free(c->h));
        bury(c->h);
        c->h = 0;
    }
}

static double resident_mb(void) {
#if defined(__APPLE__)
    struct mach_task_basic_info i;
    mach_msg_type_number_t k = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&i, &k) == KERN_SUCCESS)
        return (double)i.resident_size / 1048576.0;
#endif
    return 0;
}

/* Bytes in live heap blocks: ASan's count when it is on, else the system allocator's. */
static uint64_t live_bytes(void) {
#if defined(LIVE_BYTES)
    return LIVE_BYTES();
#elif defined(__APPLE__)
    malloc_statistics_t s;
    malloc_zone_statistics(NULL, &s);
    return s.size_in_use;
#else
    return 0;
#endif
}

/* Open every readable file, edit, lay out, save, and free it all. */
static void whole_cycle(void) {
    uint64_t c = 0, d = 0, t = 0, b = 0;
    CALL(S(0), nl_ctx_new(1, 0, &c));
    for (int i = 0; i < nfiles; i++) {
        if (CALL(files[i].good ? S(0) : S(4) | S(5), nl_doc_open_docx(c, files[i].d, files[i].n, &d)) != 0) continue;
        CALL(S(0), nl_txn_begin(c, d, &t));
        CALL(S(0), nl_txn_insert_text(c, t, 0, 0, (const uint8_t *)"x\ny", 3));
        CALL(S(0), nl_txn_commit(c, t));
        CALL(S(0), nl_doc_layout(c, d, 612000, &b));
        CALL(S(0), nl_doc_save_docx(c, d, &b));
#ifdef NL_LEAK
        *(char *volatile *)&(char *){0} = malloc(1);
#endif
    }
    CALL(S(0), nl_ctx_free(c));
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "tests/corpus/docx";
    uint64_t ops = argc > 2 ? strtoull(argv[2], NULL, 10) : 100000;
    rng = seed0 = argc > 3 ? strtoull(argv[3], NULL, 10) : 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    load(dir);
    whole_cycle(); /* first use sets up tables that stay for the life of the process */
    uint64_t live0 = live_bytes(), c = 0, d = 0;
    CALL(S(0), nl_ctx_new(1, 0, &c));
    CALL(S(0), nl_doc_new(c, &d));
    printf("live heap: %llu bytes, %llu more with a context and an empty document\n", (unsigned long long)live0,
           (unsigned long long)(live_bytes() - live0));
    CALL(S(0), nl_ctx_free(c));
    uint64_t before = live_bytes();
    for (int i = 0; i < 200; i++) whole_cycle();
    /* ASan's count is exact; the system allocator's moves with its caches, so it is only shown. */
#if defined(LIVE_BYTES)
    MUST(live_bytes() < before + 100, "the heap grows with every open-edit-save cycle");
#else
    (void)before;
#endif
    printf("live heap after 200 open-edit-save-free cycles over the corpus: %+lld bytes\n",
           (long long)(live_bytes() - live0));
    printf("seed %llu, resident MB:", (unsigned long long)seed0);
    for (op_no = 0; op_no < ops; op_no++) {
        if (op_no % (ops / 10 ? ops / 10 : 1) == 0) printf(" %.0f", resident_mb());
        step();
    }
    for (int i = 0; i < 3; i++)
        if (ctxs[i].h) CALL(S(0), nl_ctx_free(ctxs[i].h));
    long long kept = (long long)(live_bytes() - live0);
    for (int i = 0; i < nfiles; i++) free(files[i].d);
    MUST(ops < 10000 || rearranged_open > 0, "no file with rearranged XML opened");
#if defined(LIVE_BYTES)
    MUST(kept < 4096, "memory left after everything was freed");
#endif
    printf(" end %.0f\nlive heap at the end, everything freed: %+lld bytes", resident_mb(), kept);
    printf("\nrearranged XML: %llu files, %llu opened, edited, saved and read back", (unsigned long long)rearranged,
           (unsigned long long)rearranged_open);
    printf("\nfuzz_api: seed %llu, %llu ops, %llu calls, 0 failures; statuses:",
           (unsigned long long)seed0, (unsigned long long)ops, (unsigned long long)calls);
    for (int i = 0; i < 12; i++) if (counts[i]) printf(" %d:%llu", i, (unsigned long long)counts[i]);
    printf("\n");
    return 0;
}
