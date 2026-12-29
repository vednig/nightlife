/* Open one file, do what the script says, and print what each step cost.
 * usage: limits FILE [STEP...]; without steps: letter layout range save report undo reopen
 *   letter          insert "a" at the very start
 *   keys:N          N transactions that insert a letter there, each with the layout of one screen
 *   type:N          insert N letters there
 *   paste:N:AT      insert N short lines into the first paragraph
 *   delete:AT:N     delete N bytes from the first paragraph on
 *   bold            make the first letter bold
 *   layout range save report undo   the calls of those names; `save` keeps the bytes
 *   reopen          open what was saved last */
#include "nightlife.h"

#include <mach/mach.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

static double cpu_ms(void) { return (double)clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) / 1e6; }

/* The larger of peak footprint and peak resident memory. */
static double peak_mb(void) {
    task_vm_info_data_t i;
    mach_msg_type_number_t k = TASK_VM_INFO_COUNT;
    struct rusage u;
    task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&i, &k);
    getrusage(RUSAGE_SELF, &u);
    double a = (double)i.ledger_phys_footprint_peak / 1048576, b = (double)u.ru_maxrss / 1048576;
    return a > b ? a : b;
}

/* Protects this Mac from what the test is looking for: stops at 1.5 GB or 20 s of CPU time. */
static void *guard(void *unused) {
    (void)unused;
    while (peak_mb() < 1536 && cpu_ms() < 20000) usleep(2000);
    printf(" stopped=1,%.1f,%.0f\n", cpu_ms(), peak_mb());
    fflush(stdout);
    _exit(3);
}

static uint64_t ctx, doc;
static uint8_t *saved;
static uint64_t saved_len;

static int32_t edit(uint64_t at, const char *text, size_t n, uint64_t cut, int bold) {
    uint64_t txn = 0;
    int32_t st = nl_check(nl_txn_begin(ctx, doc, &txn));
    if (st) return st;
    st = nl_check(bold ? nl_txn_set_format(ctx, txn, 0, 0, 1, NL_FORMAT_BOLD, NL_FORMAT_BOLD)
                       : cut ? nl_txn_delete_text(ctx, txn, 0, at, cut) : nl_txn_insert_text(ctx, txn, 0, at, (const uint8_t *)text, n));
    int32_t end = nl_check(nl_txn_commit(ctx, txn));
    return st ? st : end;
}

static int32_t drop(int32_t st, uint64_t buf) { return st ? st : nl_check(nl_buf_free(ctx, buf)); }

static int32_t range(void) {
    uint64_t buf = 0;
    return drop(nl_check(nl_doc_layout_range(ctx, doc, 0, 0, 1000000, &buf)), buf);
}

static double slowest;

static int32_t run(const char *s) {
    unsigned long a = 0, b = 0;
    uint64_t buf = 0;
    uint32_t did = 0;
    if (!strcmp(s, "letter")) return edit(0, "a", 1, 0, 0);
    if (!strcmp(s, "bold")) return edit(0, NULL, 0, 0, 1);
    if (!strcmp(s, "layout")) return drop(nl_check(nl_doc_layout(ctx, doc, 0, &buf)), buf);
    if (!strcmp(s, "range")) return range();
    if (!strcmp(s, "report")) return drop(nl_check(nl_doc_fidelity_report(ctx, doc, &buf)), buf);
    if (!strcmp(s, "undo")) return nl_check(nl_doc_undo(ctx, doc, &did));
    if (!strcmp(s, "save")) {
        int32_t st = nl_check(nl_doc_save_docx(ctx, doc, &buf));
        if (st || (st = nl_check(nl_buf_len(ctx, buf, &saved_len)))) return st;
        free(saved);
        saved = malloc(saved_len);
        return drop(nl_check(nl_buf_copy(ctx, buf, saved, saved_len)), buf);
    }
    if (!strcmp(s, "reopen")) {
        uint64_t again = 0;
        nl_doc_close(ctx, doc);
        int32_t st = nl_check(nl_doc_open_docx(ctx, saved, saved_len, &again));
        return st ? st : nl_check(nl_doc_close(ctx, again));
    }
    if (sscanf(s, "keys:%lu", &a) == 1) {
        for (unsigned long i = 0; i < a; i++) {
            double t0 = cpu_ms();
            int32_t st = edit(0, "k", 1, 0, 0);
            if (!st) st = range();
            if (st) return st;
            if (cpu_ms() - t0 > slowest) slowest = cpu_ms() - t0;
        }
        return 0;
    }
    if (sscanf(s, "type:%lu", &a) == 1) {
        char *t = malloc(a);
        memset(t, 'a', a);
        int32_t st = edit(0, t, a, 0, 0);
        free(t);
        return st;
    }
    if (sscanf(s, "paste:%lu:%lu", &a, &b) == 2) {
        char *t = malloc(2 * a);
        for (unsigned long i = 0; i < 2 * a; i++) t[i] = i % 2 ? '\n' : 'x';
        int32_t st = edit(b, t, 2 * a, 0, 0);
        free(t);
        return st;
    }
    if (sscanf(s, "delete:%lu:%lu", &a, &b) == 2) return edit(a, NULL, 0, b, 0);
    return -1;
}

int main(int argc, char **argv) {
    static char *usual[] = {"letter", "layout", "range", "save", "report", "undo", "reopen"};
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f) return 2;
    fseek(f, 0, SEEK_END);
    size_t n = (size_t)ftell(f);
    rewind(f);
    uint8_t *d = malloc(n);
    if (fread(d, 1, n, f) != n) return 2;
    if (nl_check(nl_ctx_new(1, 0, &ctx))) return 2;
    pthread_t t;
    pthread_create(&t, NULL, guard, NULL);
    double t0 = cpu_ms();
    int32_t st = nl_check(nl_doc_open_docx(ctx, d, n, &doc));
    free(d);
    printf("open=%d,%.1f,%.0f", st, cpu_ms() - t0, peak_mb());
    char **steps = argc > 2 ? argv + 2 : usual;
    int count = argc > 2 ? argc - 2 : 7;
    for (int i = 0; st == 0 && i < count; i++) {
        t0 = cpu_ms();
        slowest = 0;
        int32_t r = run(steps[i]);
        printf(" %s=%d,%.1f,%.0f", steps[i], r, slowest > 0 ? slowest : cpu_ms() - t0, peak_mb());
        fflush(stdout);
    }
    printf("\n");
    return 0;
}
