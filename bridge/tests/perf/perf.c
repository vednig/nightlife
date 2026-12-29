/* Core-only timings of open, keystroke and save (docs/BENCHMARKS.md B-02, B-05, B-07).
 * usage: perf FILE...   one line of JSON per file, times in ms of wall time, p95 by nearest rank.
 * A keystroke is what a shell does for one: begin, insert, commit, layout of a 1000 pt viewport at the
 * edit, and copying the display list out. So are Enter, a delete that joins two paragraphs, and undo. One warm-up is discarded before each series. */
#include "nightlife.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define KEYS 500
#define RUNS 25
#define DO(call) do { int32_t st_ = nl_check(call); if (st_) { fprintf(stderr, "%s = %d\n", #call, st_); exit(1); } } while (0)

static double now(void) { return (double)clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }
static int by_value(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static void series(const char *name, double *t, int n) { /* t[0] is the warm-up */
    qsort(t + 1, (size_t)n, sizeof *t, by_value);
    printf(", \"%s\": {\"n\": %d, \"median\": %.3f, \"p95\": %.3f, \"max\": %.3f}", name, n, t[1 + n / 2], t[(n * 95 + 99) / 100], t[n]);
}

static size_t copy_out(uint64_t ctx, uint64_t buf, char **out) {
    static char *room;
    static size_t size;
    uint64_t len = 0;
    DO(nl_buf_len(ctx, buf, &len));
    if (len + 1 > size) room = realloc(room, size = 2 * len + 1);
    DO(nl_buf_copy(ctx, buf, (uint8_t *)room, len));
    room[len] = 0;
    DO(nl_buf_free(ctx, buf));
    if (out) *out = room;
    return len;
}

static uint64_t number(const char *s, const char *key) { const char *p = strstr(s, key); return p ? strtoull(p + strlen(key), NULL, 10) : 0; }

/* What a shell does to show 1000 pt of the document from y on. */
static size_t show(uint64_t ctx, uint64_t doc, uint64_t y) {
    uint64_t buf = 0;
    DO(nl_doc_layout_range(ctx, doc, 612000, y, y + 1000000, &buf));
    return copy_out(ctx, buf, NULL);
}

static void insert(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t at, const char *text) {
    uint64_t txn = 0;
    DO(nl_txn_begin(ctx, doc, &txn));
    DO(nl_txn_insert_text(ctx, txn, para, at, (const uint8_t *)text, strlen(text)));
    DO(nl_txn_commit(ctx, txn));
}

/* Type KEYS letters in the middle of a paragraph; split it, join it again and undo that, KEYS times. */
static void edits(uint64_t ctx, uint64_t doc, uint64_t y, uint64_t para) {
    static double key_edit[KEYS + 1], key[KEYS + 1], enter[KEYS + 1], join[KEYS + 1], undo[KEYS + 1];
    uint64_t buf = 0, txn = 0;
    size_t bytes = 0;
    uint32_t did = 0;
    DO(nl_doc_paragraph_text(ctx, doc, para, &buf));
    uint64_t at = copy_out(ctx, buf, NULL) / 2;
    for (int i = 0; i <= KEYS; i++) {
        double t0 = now();
        insert(ctx, doc, para, at, "a");
        key_edit[i] = now() - t0;
        bytes = show(ctx, doc, y);
        key[i] = now() - t0;
    }
    for (int i = 0; i <= KEYS; i++) {
        double t0 = now();
        insert(ctx, doc, para, at, "\n");
        show(ctx, doc, y);
        enter[i] = now() - t0;
        t0 = now();
        DO(nl_txn_begin(ctx, doc, &txn));
        DO(nl_txn_delete_text(ctx, txn, para, at, 1));
        DO(nl_txn_commit(ctx, txn));
        show(ctx, doc, y);
        join[i] = now() - t0;
        t0 = now();
        DO(nl_doc_undo(ctx, doc, &did));
        show(ctx, doc, y);
        undo[i] = now() - t0;
        DO(nl_doc_undo(ctx, doc, &did));
        show(ctx, doc, y);
    }
    series("key_edit", key_edit, KEYS);
    series("key", key, KEYS);
    printf(", \"key_bytes\": %zu", bytes);
    series("enter", enter, KEYS);
    series("join", join, KEYS);
    series("undo", undo, KEYS);
}

/* Scroll through the document in steps of 120 pt, or of what makes KEYS steps. */
static void scroll(uint64_t ctx, uint64_t doc, uint64_t height) {
    static double t[KEYS + 1];
    uint64_t step = height / KEYS > 120000 ? height / KEYS : 120000;
    for (int i = 0; i <= KEYS; i++) {
        double t0 = now();
        show(ctx, doc, (uint64_t)i * step % height);
        t[i] = now() - t0;
    }
    series("scroll", t, KEYS);
}

int main(int argc, char **argv) {
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    for (int a = 1; a < argc; a++) {
        FILE *f = fopen(argv[a], "rb");
        if (!f) return 2;
        fseek(f, 0, SEEK_END);
        size_t n = (size_t)ftell(f);
        rewind(f);
        uint8_t *d = malloc(n);
        if (fread(d, 1, n, f) != n) return 2;
        fclose(f);
        double open[RUNS + 1], first[RUNS + 1], save[RUNS + 1], full[RUNS + 1], copy[RUNS + 1];
        uint64_t ctx = 0, doc = 0, buf = 0, paras = 0;
        size_t full_bytes = 0;
        DO(nl_ctx_new(NL_ABI_MAJOR, NL_ABI_MINOR, &ctx));
        for (int i = 0; i <= RUNS; i++) {
            if (i) DO(nl_doc_close(ctx, doc));
            double t0 = now();
            DO(nl_doc_open_docx(ctx, d, n, &doc));
            open[i] = now() - t0;
            DO(nl_doc_layout_range(ctx, doc, 612000, 0, 1000000, &buf));
            copy_out(ctx, buf, NULL);
            first[i] = now() - t0;
        }
        char *json = NULL;
        DO(nl_doc_paragraph_count(ctx, doc, &paras));
        DO(nl_doc_layout_range(ctx, doc, 612000, 0, 1, &buf));
        copy_out(ctx, buf, &json);
        uint64_t pages = number(json, "\"pages\":"), height = number(json, "\"h\":"), y = pages / 2 * height;
        /* The first paragraph in sight there. */
        DO(nl_doc_layout_range(ctx, doc, 612000, y, y + 1000000, &buf));
        copy_out(ctx, buf, &json);
        uint64_t para = number(strstr(json, "\"lines\""), "\"para\":") + 1;
        const char *slash = strrchr(argv[a], '/');
        printf("{\"file\": \"%s\", \"bytes\": %zu, \"pages\": %llu, \"paragraphs\": %llu", slash ? slash + 1 : argv[a], n,
               (unsigned long long)pages, (unsigned long long)paras);
        series("open", open, RUNS);
        series("open_and_first_view", first, RUNS);
        if (para >= paras) para = 0; /* one paragraph all over the page */
        edits(ctx, doc, y, para);
        scroll(ctx, doc, pages * height);
        for (int i = 0; i <= RUNS; i++) {
            double t0 = now();
            DO(nl_doc_layout(ctx, doc, 612000, &buf));
            double t1 = now();
            full_bytes = copy_out(ctx, buf, NULL);
            full[i] = now() - t0;
            copy[i] = now() - t1;
            t0 = now();
            DO(nl_doc_save_docx(ctx, doc, &buf));
            copy_out(ctx, buf, NULL);
            save[i] = now() - t0;
        }
        series("full_layout", full, RUNS);
        series("copy_out", copy, RUNS);
        printf(", \"full_bytes\": %zu", full_bytes);
        series("save", save, RUNS);
        printf("}\n");
        DO(nl_ctx_free(ctx));
        free(d);
    }
    return 0;
}
