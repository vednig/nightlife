/* usage: roundtrip IN OUT [insert TEXT | split | join | format]: open IN, optionally insert text at the
 * start of the first paragraph, split every paragraph in half, join them all, or format every one, in
 * one transaction; save to OUT. roundtrip.py compares the two files without using the core. */
#include "nightlife.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DO(call) do { int32_t st_ = nl_check(call); if (st_) { fprintf(stderr, "%s = %d\n", #call, st_); return 1; } } while (0)

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END);
    size_t n = (size_t)ftell(f);
    rewind(f);
    uint8_t *in = malloc(n ? n : 1);
    if (fread(in, 1, n, f) != n) return 2;
    fclose(f);
    uint64_t ctx = 0, doc = 0, txn = 0, buf = 0, len = 0;
    DO(nl_ctx_new(NL_ABI_MAJOR, NL_ABI_MINOR, &ctx));
    DO(nl_doc_open_docx(ctx, in, n, &doc));
    const char *mode = argc > 3 ? argv[3] : "";
    uint64_t count = 0;
    DO(nl_doc_paragraph_count(ctx, doc, &count));
    if (*mode) DO(nl_txn_begin(ctx, doc, &txn));
    if (!strcmp(mode, "insert") && argc > 4) DO(nl_txn_insert_text(ctx, txn, 0, 0, (const uint8_t *)argv[4], strlen(argv[4])));
    for (uint64_t p = count; *mode && p-- > 0;) {
        DO(nl_doc_paragraph_text(ctx, doc, p, &buf));
        DO(nl_buf_len(ctx, buf, &len));
        uint64_t half = 0, next = 0;
        while (half < len / 2) { DO(nl_doc_boundary(ctx, doc, p, half, NL_BOUNDARY_GRAPHEME, NL_DIR_NEXT, &next)); half = next; }
        if (!strcmp(mode, "split")) DO(nl_txn_insert_text(ctx, txn, p, half, (const uint8_t *)"\n", 1));
        if (!strcmp(mode, "join") && p + 1 < count) DO(nl_txn_delete_text(ctx, txn, p, len, 1));
        if (!strcmp(mode, "format")) {
            DO(nl_txn_set_format(ctx, txn, p, 0, half, 7, 7));
            DO(nl_txn_set_format(ctx, txn, p, half, len - half, 7, 0));
        }
    }
    if (*mode) DO(nl_txn_commit(ctx, txn));
    DO(nl_doc_save_docx(ctx, doc, &buf));
    DO(nl_buf_len(ctx, buf, &len));
    uint8_t *out = malloc(len ? len : 1);
    DO(nl_buf_copy(ctx, buf, out, len));
    f = fopen(argv[2], "wb");
    if (!f || fwrite(out, 1, len, f) != len || fclose(f)) return 2;
    DO(nl_ctx_free(ctx));
    free(in);
    free(out);
    return 0;
}
