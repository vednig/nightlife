/* Open one file, put one letter at its start, lay it out, save it, and print what each step cost.
 * usage: limits FILE */
#include "nightlife.h"

#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>

static double cpu_ms(void) { return (double)clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) / 1e6; }

static double peak_mb(void) {
    task_vm_info_data_t i;
    mach_msg_type_number_t k = TASK_VM_INFO_COUNT;
    task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&i, &k);
    return (double)i.ledger_phys_footprint_peak / 1048576;
}

#define STEP(name, call)                                               \
    do {                                                               \
        double t0 = cpu_ms();                                          \
        int32_t st = nl_check(call);                                   \
        printf("%s_status=%d %s_ms=%.1f %s_mb=%.0f ", name, st, name, cpu_ms() - t0, name, peak_mb()); \
        if (st) goto done;                                             \
    } while (0)

int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f) return 2;
    fseek(f, 0, SEEK_END);
    size_t n = (size_t)ftell(f);
    rewind(f);
    uint8_t *d = malloc(n);
    if (fread(d, 1, n, f) != n) return 2;
    uint64_t ctx = 0, doc = 0, txn = 0, buf = 0;
    if (nl_check(nl_ctx_new(1, 0, &ctx))) return 2;
    STEP("open", nl_doc_open_docx(ctx, d, n, &doc));
    if (nl_check(nl_txn_begin(ctx, doc, &txn))) return 2;
    STEP("insert", nl_txn_insert_text(ctx, txn, 0, 0, (const uint8_t *)"a", 1));
    STEP("commit", nl_txn_commit(ctx, txn));
    STEP("layout", nl_doc_layout(ctx, doc, 612000, &buf));
    if (nl_check(nl_buf_free(ctx, buf))) return 2;
    STEP("save", nl_doc_save_docx(ctx, doc, &buf));
    STEP("report", nl_doc_fidelity_report(ctx, doc, &buf));
done:
    printf("peak_mb=%.0f\n", peak_mb());
    return 0;
}
