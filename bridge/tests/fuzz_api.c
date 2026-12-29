/* Seeded random API sequences: contexts, documents, transactions and buffers, with stale, foreign and
 * made-up handles, bad offsets, bad UTF-8 and damaged files mixed in.
 * usage: fuzz_api <corpus dir> [ops] [seed]
 *
 * Checked on every call: no trap, and the status is one the contract allows for that handle state.
 * Checked along the way: paragraph text is valid UTF-8, abort and undo restore the text exactly,
 * two saves in a row are identical, and a saved document reopens with the same text. */
#include "nightlife.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
    uint32_t kind = 1 + (uint32_t)below(2);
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
        CALL(S(0) | S(7), nl_txn_insert_text(c, txn, p, off, copy, k));
        free(copy);
        break;
    }
    case 4: case 5: CALL(S(0) | S(7), nl_txn_delete_text(c, txn, p, off, cnt)); break;
    default: {
        uint32_t mask = (uint32_t)below(9);
        CALL(S(0) | S(7) | (mask > 7 ? S(2) : 0), nl_txn_set_format(c, txn, p, off, cnt, mask, (uint32_t)below(8)));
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
    } else if (r < 76) {
        open_file(c);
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
    for (int i = 0; i < 200; i++) whole_cycle();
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
    printf(" end %.0f\nlive heap at the end, everything freed: %+lld bytes", resident_mb(), kept);
    printf("\nfuzz_api: seed %llu, %llu ops, %llu calls, 0 failures; statuses:",
           (unsigned long long)seed0, (unsigned long long)ops, (unsigned long long)calls);
    for (int i = 0; i < 12; i++) if (counts[i]) printf(" %d:%llu", i, (unsigned long long)counts[i]);
    printf("\n");
    return 0;
}
