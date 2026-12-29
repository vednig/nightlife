/* Open one file, do what the script says, and print what each step cost.
 * usage: limits FILE [STEP...]; without steps: letter layout range save report undo reopen
 *   letter          insert "a" at the very start
 *   keys:N          N transactions that insert a letter there, each with the layout of one screen
 *   type:N          insert N letters there
 *   paste:N:AT      insert N short lines into the first paragraph
 *   delete:AT:N     delete N bytes from the first paragraph on
 *   bold            make the first letter bold
 *   enter:AT        split the first paragraph there
 *   clear           delete the text of the whole document
 *   halve           split paragraphs in the middle until a letter can be typed into each; every split must do
 *   layout range save report undo   the calls of those names; `save` keeps the bytes
 *   reopen          close the document, which must give its memory back, and open what was saved last in a new
 *                   process: this one's resident memory still counts freed pages that the system may take any time */
#include "nightlife.h"

#include <mach/mach.h>
#include <pthread.h>
#include <stdbool.h>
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

/* Memory the process holds now. */
static double held_mb(void) {
    task_vm_info_data_t i;
    mach_msg_type_number_t k = TASK_VM_INFO_COUNT;
    task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&i, &k);
    return (double)i.phys_footprint / 1048576;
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

static int32_t edit_at(uint64_t para, uint64_t at, const char *text, size_t n, uint64_t cut, int bold) {
    uint64_t txn = 0;
    int32_t st = nl_check(nl_txn_begin(ctx, doc, &txn));
    if (st) return st;
    st = nl_check(bold ? nl_txn_set_format(ctx, txn, para, 0, 1, NL_FORMAT_BOLD, NL_FORMAT_BOLD)
                       : cut ? nl_txn_delete_text(ctx, txn, para, at, cut) : nl_txn_insert_text(ctx, txn, para, at, (const uint8_t *)text, n));
    int32_t end = nl_check(nl_txn_commit(ctx, txn));
    return st ? st : end;
}

static int32_t edit(uint64_t at, const char *text, size_t n, uint64_t cut, int bold) { return edit_at(0, at, text, n, cut, bold); }

static int32_t drop(int32_t st, uint64_t buf) { return st ? st : nl_check(nl_buf_free(ctx, buf)); }

static int32_t range(void) {
    uint64_t buf = 0;
    return drop(nl_check(nl_doc_layout_range(ctx, doc, 0, 0, 1000000, &buf)), buf);
}

static double slowest;

static int32_t length(uint64_t para, uint64_t *n) {
    uint64_t buf = 0;
    int32_t st = nl_check(nl_doc_paragraph_text(ctx, doc, para, &buf));
    return st ? st : drop(nl_check(nl_buf_len(ctx, buf, n)), buf);
}

static int32_t clear(void) {
    uint64_t count = 0, n = 0, all = 0;
    int32_t st = nl_check(nl_doc_paragraph_count(ctx, doc, &count));
    for (uint64_t i = 0; !st && i < count; i++) {
        st = length(i, &n);
        all += n + (i > 0);
    }
    return st ? st : edit_at(0, 0, NULL, 0, all, 0);
}

static int32_t halve(void) {
    uint64_t count = 0, n = 0;
    for (uint64_t i = 0; !nl_check(nl_doc_paragraph_count(ctx, doc, &count)) && i < count;) {
        double t0 = cpu_ms();
        int32_t st = edit_at(i, 0, "k", 1, 0, 0);
        if (st == NL_E_UNSUPPORTED) {
            if ((st = length(i, &n)) || (st = edit_at(i, n / 2, "\n", 1, 0, 0))) return st;
        } else if (st) return st;
        else i++;
        if (cpu_ms() - t0 > slowest) slowest = cpu_ms() - t0;
    }
    /* It was too long to begin with. */
    return count > 1 ? 0 : -1;
}

static const char *self;
static double child_mb;

static int32_t reopen(void) {
    char path[] = "/tmp/nl-limits-XXXXXX", line[1200];
    int32_t st = nl_check(nl_doc_close(ctx, doc));
    if (st) return st;
    if (held_mb() - (double)saved_len / 1048576 > 64) return -2;
    int fd = mkstemp(path);
    if (fd < 0) return -1;
    bool written = write(fd, saved, saved_len) == (ssize_t)saved_len;
    close(fd);
    snprintf(line, sizeof line, "'%s' %s range", self, path);
    FILE *p = popen(line, "r");
    st = -1;
    if (!p || !written || fscanf(p, "open=%d,%lf,%lf", &st, &slowest, &child_mb) != 3) st = -1;
    if (p) pclose(p);
    unlink(path);
    return st;
}

static int32_t run(const char *s) {
    unsigned long a = 0, b = 0;
    uint64_t buf = 0;
    uint32_t did = 0;
    if (!strcmp(s, "letter")) return edit(0, "a", 1, 0, 0);
    if (!strcmp(s, "bold")) return edit(0, NULL, 0, 0, 1);
    if (!strcmp(s, "clear")) return clear();
    if (!strcmp(s, "halve")) return halve();
    if (sscanf(s, "enter:%lu", &a) == 1) return edit(a, "\n", 1, 0, 0);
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
        return reopen();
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
    self = argv[0];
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
        slowest = child_mb = 0;
        int32_t r = run(steps[i]);
        printf(" %s=%d,%.1f,%.0f", steps[i], r, slowest > 0 ? slowest : cpu_ms() - t0, child_mb > 0 ? child_mb : peak_mb());
        fflush(stdout);
    }
    printf("\n");
    return 0;
}
