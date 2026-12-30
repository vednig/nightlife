/* Contract test for docs/BRIDGE.md v1.5: every function, its error paths, and trap reporting.
 * usage: contract_test <corpus dir>   (tests/corpus/docx) */
#include "nightlife.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*Task)(void *);
#ifdef _WIN32
#include <windows.h>
typedef struct { HANDLE id; Task run; void *arg; } Thread;
static DWORD WINAPI thread_main(void *t) { ((Thread *)t)->run(((Thread *)t)->arg); return 0; }
static void start_thread(Thread *t) { t->id = CreateThread(NULL, 0, thread_main, t, 0, NULL); }
static void join_thread(Thread *t) { WaitForSingleObject(t->id, INFINITE); CloseHandle(t->id); }
#else
#include <pthread.h>
typedef struct { pthread_t id; Task run; void *arg; } Thread;
static void *thread_main(void *t) { ((Thread *)t)->run(((Thread *)t)->arg); return NULL; }
static void start_thread(Thread *t) { if (pthread_create(&t->id, NULL, thread_main, t)) abort(); }
static void join_thread(Thread *t) { pthread_join(t->id, NULL); }
#endif
static void run_thread(Task run, void *arg) {
    Thread t = {.run = run, .arg = arg};
    start_thread(&t);
    join_thread(&t);
}

static int checks, failures;

/* Every call must leave the trap record clear, whatever status it returns. */
#define EXPECT(call, want)                                                                              \
    do {                                                                                                \
        int32_t got_ = nl_check(call);                                                                  \
        checks++;                                                                                       \
        if (got_ != (want)) {                                                                           \
            failures++;                                                                                 \
            printf("FAIL %s:%d  %s = %d, want %d (trap %d)\n", __FILE__, __LINE__, #call, got_, (want), \
                   blood_last_trap_code());                                                             \
        }                                                                                               \
    } while (0)
#define TRUE(cond)                                                       \
    do {                                                                 \
        checks++;                                                        \
        if (!(cond)) {                                                   \
            failures++;                                                  \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                \
    } while (0)

static const uint64_t MADE_UP[] = {0, 1, 42, 0x1234567890abcdefULL, UINT64_MAX};
#define FOR_BAD(h) for (size_t i_ = 0, once_ = 1; i_ < 5; i_++, once_ = 1) for (uint64_t h = MADE_UP[i_]; once_; once_ = 0)

static const uint8_t *B(const char *s) { return (const uint8_t *)s; }

static int alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

/* Does the text name a product of another company? (docs/BRIDGE.md, "User-visible strings") */
static int names_a_product(const char *s) {
    static const char *const names[] = {"Microsoft", "Word", "Excel", "PowerPoint", "Office", "365"};
    for (int i = 0; i < 6; i++)
        for (const char *p = s; (p = strstr(p, names[i])) != NULL; p++)
            if ((p == s || !alnum(p[-1])) && !alnum(p[strlen(names[i])])) return 1;
    return 0;
}

/* Buffer contents as a NUL-terminated string. Whatever the core says in this test names no product; frees the buffer handle. */
static char *text_of(uint64_t ctx, uint64_t buf, size_t *len_out) {
    uint64_t len = 0;
    EXPECT(nl_buf_len(ctx, buf, &len), NL_OK);
    char *s = malloc(len + 1);
    EXPECT(nl_buf_copy(ctx, buf, (uint8_t *)s, len), NL_OK);
    s[len] = 0;
    if (names_a_product(s)) printf("  names a product: %s\n", s);
    TRUE(!names_a_product(s));
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    if (len_out) *len_out = len;
    return s;
}

static int para_is(uint64_t ctx, uint64_t doc, uint64_t para, const char *want) {
    uint64_t buf = 0;
    EXPECT(nl_doc_paragraph_text(ctx, doc, para, &buf), NL_OK);
    char *s = text_of(ctx, buf, NULL);
    int same = strcmp(s, want) == 0;
    if (!same) printf("  paragraph %llu is \"%s\", want \"%s\"\n", (unsigned long long)para, s, want);
    free(s);
    return same;
}

static int last_error_has(uint64_t ctx, const char *part) {
    uint64_t buf = 0;
    EXPECT(nl_ctx_last_error(ctx, &buf), NL_OK);
    char *s = text_of(ctx, buf, NULL);
    int has = strstr(s, part) != NULL;
    if (!has) printf("  last error is \"%s\", want \"%s\"\n", s, part);
    free(s);
    return has;
}

static uint8_t *read_file(const char *dir, const char *name, size_t *len) {
    char path[4096];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("cannot open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END);
    *len = (size_t)ftell(f);
    rewind(f);
    uint8_t *d = malloc(*len + 1);
    if (fread(d, 1, *len, f) != *len) exit(2);
    fclose(f);
    return d;
}

static void test_version_and_context(void) {
    uint64_t ctx = 7;
    TRUE(nl_abi_version() == 0x00010005u);
    TRUE(NL_ABI_MAJOR == 1 && NL_ABI_MINOR == 5);
    TRUE(blood_last_trap_code() == 0);
    EXPECT(nl_ctx_new(2, 0, &ctx), NL_E_VERSION);
    TRUE(ctx == 0);
    EXPECT(nl_ctx_new(0, 0, &ctx), NL_E_VERSION);
    EXPECT(nl_ctx_new(1, NL_ABI_MINOR + 1, &ctx), NL_E_VERSION);
    /* A shell built for an older minor version still starts. */
    for (uint32_t older = 0; older <= 4; older++) {
        EXPECT(nl_ctx_new(1, older, &ctx), NL_OK);
        EXPECT(nl_ctx_free(ctx), NL_OK);
    }
    EXPECT(nl_ctx_new(1, 0, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_ctx_new(1, 0, &ctx), NL_OK);
    TRUE(ctx != 0);
    FOR_BAD(h) EXPECT(nl_ctx_free(h), NL_E_INVALID_HANDLE);
    uint64_t doc = 0, buf = 0;
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    TRUE(last_error_has(ctx, ""));
    EXPECT(nl_doc_close(ctx, 99), NL_E_INVALID_HANDLE);
    TRUE(last_error_has(ctx, "not an open document"));
    EXPECT(nl_ctx_last_error(ctx, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_ctx_free(ctx), NL_OK);
    EXPECT(nl_ctx_free(ctx), NL_E_INVALID_HANDLE); /* double free */
    EXPECT(nl_ctx_last_error(ctx, &buf), NL_E_INVALID_HANDLE);
    EXPECT(nl_doc_close(ctx, doc), NL_E_INVALID_HANDLE); /* children went with it */
}

static void test_status_texts(void) {
    TRUE(nl_status_text(NL_OK)[0] == 0);
    for (int32_t st = 1; st <= 12; st++) TRUE(strlen(nl_status_text(st)) > 20 && !names_a_product(nl_status_text(st)));
    TRUE(names_a_product("not a Word document") && names_a_product("Office") && !names_a_product("Words, 3650"));
}

static void test_buffers(uint64_t ctx) {
    uint64_t buf = 0, len = 0;
    uint8_t dst[8192];
    EXPECT(nl_command_list(ctx, &buf), NL_OK);
    EXPECT(nl_buf_len(ctx, buf, &len), NL_OK);
    TRUE(len > 100 && len < sizeof dst);
    EXPECT(nl_buf_len(ctx, buf, NULL), NL_E_INVALID_ARG);
    memset(dst, 0xAA, sizeof dst);
    EXPECT(nl_buf_copy(ctx, buf, dst, len - 1), NL_E_RANGE);
    TRUE(dst[0] == 0xAA);
    EXPECT(nl_buf_copy(ctx, buf, NULL, len), NL_E_INVALID_ARG);
    EXPECT(nl_buf_copy(ctx, buf, dst, len + 1), NL_OK);
    TRUE(dst[0] == '{' && dst[len] == 0xAA);
    FOR_BAD(h) {
        EXPECT(nl_buf_len(ctx, h, &len), NL_E_INVALID_HANDLE);
        EXPECT(nl_buf_copy(ctx, h, dst, sizeof dst), NL_E_INVALID_HANDLE);
        EXPECT(nl_buf_free(ctx, h), NL_E_INVALID_HANDLE);
    }
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    EXPECT(nl_buf_free(ctx, buf), NL_E_INVALID_HANDLE); /* double free */
    EXPECT(nl_buf_len(ctx, buf, &len), NL_E_INVALID_HANDLE);
}

static void test_handles_are_typed_and_scoped(uint64_t ctx) {
    uint64_t other = 0, doc = 0, buf = 0, n = 0, foreign = 0;
    EXPECT(nl_ctx_new(1, 0, &other), NL_OK);
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_doc_new(other, &foreign), NL_OK);
    TRUE(doc != foreign);
    EXPECT(nl_doc_paragraph_count(ctx, foreign, &n), NL_E_INVALID_HANDLE);
    EXPECT(nl_doc_paragraph_count(other, doc, &n), NL_E_INVALID_HANDLE);
    EXPECT(nl_command_list(ctx, &buf), NL_OK);
    EXPECT(nl_doc_close(ctx, buf), NL_E_INVALID_HANDLE);
    EXPECT(nl_buf_free(ctx, doc), NL_E_INVALID_HANDLE);
    EXPECT(nl_txn_commit(ctx, doc), NL_E_INVALID_HANDLE);
    for (uint64_t k = 0; k < 64; k++) { /* arithmetic on a handle gives nothing that was issued (BA-08) */
        EXPECT(nl_txn_commit(ctx, doc + k), NL_E_INVALID_HANDLE);
        EXPECT(nl_txn_abort(ctx, doc - k), NL_E_INVALID_HANDLE);
    }
    EXPECT(nl_doc_paragraph_count(doc, doc, &n), NL_E_INVALID_HANDLE);
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_ctx_free(other), NL_OK);
}

static void test_documents(uint64_t ctx, const char *corpus) {
    uint64_t doc = 5, buf = 5, n = 0;
    uint32_t dirty = 9, did = 9;
    size_t len = 0, len2 = 0;
    EXPECT(nl_doc_new(ctx, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_doc_paragraph_count(ctx, doc, &n), NL_OK);
    TRUE(n == 1);
    EXPECT(nl_doc_paragraph_count(ctx, doc, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_paragraph_text(ctx, doc, 1, &buf), NL_E_RANGE);
    TRUE(buf == 0);
    EXPECT(nl_doc_paragraph_text(ctx, doc, UINT64_MAX, &buf), NL_E_RANGE);
    EXPECT(nl_doc_paragraph_text(ctx, doc, 0, NULL), NL_E_INVALID_ARG);
    TRUE(para_is(ctx, doc, 0, ""));
    EXPECT(nl_doc_is_dirty(ctx, doc, &dirty), NL_OK);
    TRUE(dirty == 0);
    EXPECT(nl_doc_is_dirty(ctx, doc, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_undo(ctx, doc, &did), NL_OK);
    TRUE(did == 0);
    EXPECT(nl_doc_redo(ctx, doc, &did), NL_OK);
    TRUE(did == 0);
    EXPECT(nl_doc_undo(ctx, doc, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_redo(ctx, doc, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_fidelity_report(ctx, doc, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_save_docx(ctx, doc, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_layout(ctx, doc, 612000, NULL), NL_E_INVALID_ARG);
    FOR_BAD(h) {
        EXPECT(nl_doc_paragraph_count(ctx, h, &n), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_paragraph_text(ctx, h, 0, &buf), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_fidelity_report(ctx, h, &buf), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_is_dirty(ctx, h, &dirty), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_mark_saved(ctx, h), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_boundary(ctx, h, 0, 0, 1, 1, &n), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_save_docx(ctx, h, &buf), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_undo(ctx, h, &did), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_redo(ctx, h, &did), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_layout(ctx, h, 612000, &buf), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_layout_range(ctx, h, 612000, 0, 1, &buf), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_close(ctx, h), NL_E_INVALID_HANDLE);
        EXPECT(nl_doc_new(h, &n), NL_E_INVALID_HANDLE);
        EXPECT(nl_command_list(h, &n), NL_E_INVALID_HANDLE);
    }

    /* New document -> save -> reopen, twice, with identical bytes. */
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    char *a = text_of(ctx, buf, &len);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    char *b = text_of(ctx, buf, &len2);
    TRUE(len == len2 && memcmp(a, b, len) == 0 && memcmp(a, "PK", 2) == 0);
    uint64_t again = 0;
    EXPECT(nl_doc_open_docx(ctx, (uint8_t *)a, len, &again), NL_OK);
    EXPECT(nl_doc_close(ctx, again), NL_OK);
    free(a);
    free(b);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_E_INVALID_HANDLE); /* double close */

    /* Input checks. */
    EXPECT(nl_doc_open_docx(ctx, NULL, 0, &doc), NL_E_FORMAT);
    TRUE(doc == 0);
    EXPECT(nl_doc_open_docx(ctx, NULL, 10, &doc), NL_E_INVALID_ARG);
    EXPECT(nl_doc_open_docx(ctx, B("PK"), 2, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_open_docx(ctx, B("garbage"), 7, &doc), NL_E_FORMAT);
    const struct { const char *name; int32_t status; const char *why; } bad[] = {
        {"95-ascii-bytes.docx", NL_E_FORMAT, "damaged"},
        {"90-corrupt.docx", NL_E_FORMAT, "damaged"},         {"91-truncated.docx", NL_E_FORMAT, "damaged"},
        {"92-encrypted.docx", NL_E_UNSUPPORTED, "encrypted"}, {"93-legacy.doc", NL_E_UNSUPPORTED, "legacy"},
        {"94-not-a-zip.docx", NL_E_FORMAT, "is not a DOCX document"}};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        uint8_t *d = read_file(corpus, bad[i].name, &len);
        EXPECT(nl_doc_open_docx(ctx, d, len, &doc), bad[i].status);
        TRUE(last_error_has(ctx, bad[i].why));
        /* A sentence for the user, without names from inside the core. */
        EXPECT(nl_ctx_last_error(ctx, &buf), NL_OK);
        char *why = text_of(ctx, buf, NULL);
        TRUE(why[0] >= 'A' && why[0] <= 'Z' && why[strlen(why) - 1] == '.');
        TRUE(!strstr(why, "Error") && !strstr(why, "Fault") && !strstr(why, "ZIP") && !strstr(why, "XML") && !strstr(why, "Malformed"));
        free(why);
        free(d);
    }

    /* A real file: fidelity report and an edit that keeps the table. */
    uint8_t *d = read_file(corpus, "03-table.docx", &len);
    EXPECT(nl_doc_open_docx(ctx, d, len, &doc), NL_OK);
    memset(d, 0, len); /* the core copied it */
    free(d);
    EXPECT(nl_doc_fidelity_report(ctx, doc, &buf), NL_OK);
    a = text_of(ctx, buf, NULL);
    TRUE(strstr(a, "\"construct\":\"w:tbl\",\"count\":1,\"handling\":\"placeholder-rendered\"") != NULL);
    TRUE(strstr(a, "\"content_loss\":false") != NULL);
    free(a);
    uint64_t txn = 0;
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("Edited. "), 8), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    a = text_of(ctx, buf, &len);
    EXPECT(nl_doc_open_docx(ctx, (uint8_t *)a, len, &again), NL_OK);
    free(a);
    TRUE(para_is(ctx, again, 0, "Edited. Before the table."));
    EXPECT(nl_doc_fidelity_report(ctx, again, &buf), NL_OK);
    a = text_of(ctx, buf, NULL);
    TRUE(strstr(a, "\"construct\":\"w:tbl\",\"count\":1") != NULL);
    free(a);
    EXPECT(nl_doc_close(ctx, again), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

static void test_transactions(uint64_t ctx) {
    uint64_t doc = 0, txn = 0, second = 7, buf = 0, n = 0;
    uint32_t dirty = 0, did = 0;
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &second), NL_E_TXN_STATE);
    TRUE(second == 0);
    EXPECT(nl_doc_undo(ctx, doc, &did), NL_E_TXN_STATE);
    EXPECT(nl_doc_redo(ctx, doc, &did), NL_E_TXN_STATE);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_E_TXN_STATE);
    FOR_BAD(h) {
        EXPECT(nl_txn_begin(ctx, h, &second), NL_E_INVALID_HANDLE);
        EXPECT(nl_txn_insert_text(ctx, h, 0, 0, B("x"), 1), NL_E_INVALID_HANDLE);
        EXPECT(nl_txn_delete_text(ctx, h, 0, 0, 1), NL_E_INVALID_HANDLE);
        EXPECT(nl_txn_set_format(ctx, h, 0, 0, 1, 1, 1), NL_E_INVALID_HANDLE);
        EXPECT(nl_txn_commit(ctx, h), NL_E_INVALID_HANDLE);
        EXPECT(nl_txn_abort(ctx, h), NL_E_INVALID_HANDLE);
    }

    /* Insert: UTF-8, boundaries, ranges, control characters, paragraph splits. */
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("h\xc3\xa9llo"), 6), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("\xff\xfe"), 2), NL_E_UTF8);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("\xc3"), 1), NL_E_UTF8);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("\xed\xa0\x80"), 3), NL_E_UTF8); /* surrogate */
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 2, B("x"), 1), NL_E_RANGE);           /* inside é */
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 7, B("x"), 1), NL_E_RANGE);
    EXPECT(nl_txn_insert_text(ctx, txn, 1, 0, B("x"), 1), NL_E_RANGE);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, UINT64_MAX, B("x"), 1), NL_E_RANGE);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, NULL, 1), NL_E_INVALID_ARG);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, NULL, 0), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("a\0b"), 3), NL_E_INVALID_ARG);
    TRUE(para_is(ctx, doc, 0, "h\xc3\xa9llo")); /* failures changed nothing */
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 3, B("1\n2"), 3), NL_OK);
    EXPECT(nl_doc_paragraph_count(ctx, doc, &n), NL_OK);
    TRUE(n == 2 && para_is(ctx, doc, 0, "h\xc3\xa9" "1") && para_is(ctx, doc, 1, "2llo"));

    /* Delete: inside, boundary, joining, past the end. */
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 2, 1), NL_E_RANGE);
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 0, 2), NL_E_RANGE);
    EXPECT(nl_txn_delete_text(ctx, txn, 1, 0, 5), NL_E_RANGE);
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 0, UINT64_MAX), NL_E_RANGE);
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 3, 3), NL_OK); /* "1", the break, "2" */
    TRUE(para_is(ctx, doc, 0, "h\xc3\xa9llo"));

    /* Format. */
    EXPECT(nl_txn_set_format(ctx, txn, 0, 0, 3, NL_FORMAT_BOLD, NL_FORMAT_BOLD), NL_OK);
    EXPECT(nl_txn_set_format(ctx, txn, 0, 0, 2, 1, 1), NL_E_RANGE);
    EXPECT(nl_txn_set_format(ctx, txn, 0, 0, 7, 1, 1), NL_E_RANGE);
    EXPECT(nl_txn_set_format(ctx, txn, 0, 0, 3, 8, 8), NL_E_INVALID_ARG);

    EXPECT(nl_doc_is_dirty(ctx, doc, &dirty), NL_OK);
    TRUE(dirty == 1);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_E_TXN_STATE);
    EXPECT(nl_txn_abort(ctx, txn), NL_E_TXN_STATE);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("x"), 1), NL_E_TXN_STATE);
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 0, 1), NL_E_TXN_STATE);
    EXPECT(nl_txn_set_format(ctx, txn, 0, 0, 1, 1, 1), NL_E_TXN_STATE);

    /* Abort restores; one commit is one undo step. */
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("gone\n"), 5), NL_OK);
    EXPECT(nl_txn_abort(ctx, txn), NL_OK);
    EXPECT(nl_txn_abort(ctx, txn), NL_E_TXN_STATE);
    TRUE(para_is(ctx, doc, 0, "h\xc3\xa9llo"));
    EXPECT(nl_doc_undo(ctx, doc, &did), NL_OK);
    TRUE(did == 1 && para_is(ctx, doc, 0, ""));
    EXPECT(nl_doc_is_dirty(ctx, doc, &dirty), NL_OK);
    TRUE(dirty == 0);
    EXPECT(nl_doc_undo(ctx, doc, &did), NL_OK);
    TRUE(did == 0);
    EXPECT(nl_doc_redo(ctx, doc, &did), NL_OK);
    TRUE(did == 1 && para_is(ctx, doc, 0, "h\xc3\xa9llo"));

    /* Saving makes bytes; only mark_saved makes the document clean, and only up to that save. */
#define DIRTY(want) do { dirty = 9; EXPECT(nl_doc_is_dirty(ctx, doc, &dirty), NL_OK); TRUE(dirty == (want)); } while (0)
    DIRTY(1);
    EXPECT(nl_doc_mark_saved(ctx, doc), NL_E_INVALID_ARG); /* never saved */
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    DIRTY(1);
    EXPECT(nl_doc_mark_saved(ctx, doc), NL_OK);
    DIRTY(0);
    EXPECT(nl_doc_undo(ctx, doc, &did), NL_OK);
    DIRTY(1);
    EXPECT(nl_doc_redo(ctx, doc, &did), NL_OK);
    DIRTY(0);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("later "), 6), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_mark_saved(ctx, doc), NL_OK); /* the write finished after the user typed on */
    DIRTY(1);
    EXPECT(nl_doc_undo(ctx, doc, &did), NL_OK);
    DIRTY(0);

    /* Closing the document ends its transaction. */
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_E_TXN_STATE);
}

static void test_layout_and_commands(uint64_t ctx) {
    uint64_t doc = 0, txn = 0, buf = 0;
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("Hello"), 5), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_layout(ctx, doc, 1, &buf), NL_E_RANGE);
    EXPECT(nl_doc_layout(ctx, doc, 35999, &buf), NL_E_RANGE);
    EXPECT(nl_doc_layout(ctx, doc, UINT32_MAX, &buf), NL_E_RANGE);
    EXPECT(nl_doc_layout(ctx, doc, 612000, &buf), NL_OK);
    char *a = text_of(ctx, buf, NULL);
    TRUE(strcmp(a, "{\"v\":1,\"page\":{\"w\":612000,\"h\":792000,\"margin\":72000,\"margins\":{\"top\":72000,\"right\":72000,"
                   "\"bottom\":72000,\"left\":72000}},\"pages\":1,\"lines\":[{\"para\":0,\"y\":72000,\"baseline\":82474,"
                   "\"h\":13428,\"soft_break_after\":false,\"runs\":[{\"x\":72000,\"w\":23176,\"text\":\"Hello\",\"byte_start\":0,"
                   "\"font\":\"Carlito\",\"size\":11000,\"b\":0,\"i\":0,\"u\":0,\"advances\":[6854,5473,2524,2524,5801]}]}],"
                   "\"blocks\":[],\"caret_stops\":\"advances\"}") == 0);
    EXPECT(nl_doc_layout(ctx, doc, 612000, &buf), NL_OK);
    char *b = text_of(ctx, buf, NULL);
    TRUE(strcmp(a, b) == 0);
    free(a);
    free(b);
    EXPECT(nl_command_list(ctx, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_command_list(ctx, &buf), NL_OK);
    a = text_of(ctx, buf, NULL);
    TRUE(strstr(a, "\"id\":\"format.bold\"") && strstr(a, "Ctrl+B") && strstr(a, "Cmd+B"));
    free(a);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

/* Insert text at the start of a new document. */
static uint64_t doc_with(uint64_t ctx, const char *s, size_t len) {
    uint64_t doc = 0, txn = 0;
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B(s), len), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    return doc;
}

static void test_boundaries(uint64_t ctx) {
    /* 0 "e" 1 U+0301 3 " " 4 woman 8 ZWJ 11 woman 15 ZWJ 18 girl 22 " " 23 "don't" 28 "." 29 */
    const char *s = "e\xcc\x81 \xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7 don't.";
    uint64_t doc = doc_with(ctx, s, strlen(s)), at = 0;
    const struct { uint64_t from; uint32_t kind, dir; uint64_t want; } cases[] = {
        {0, 1, 0, 0},   {0, 1, 1, 3},   {1, 1, 0, 0},   {1, 1, 1, 3}, /* between the letter and its mark */
        {3, 1, 0, 0},   {3, 1, 1, 4},   {4, 1, 1, 22},  {22, 1, 0, 4},
        {8, 1, 0, 4},   {8, 1, 1, 22},  {11, 1, 0, 4},  {15, 1, 1, 22}, {18, 1, 0, 4}, /* inside the family */
        {29, 1, 1, 29}, {29, 1, 0, 28}, {0, 2, 0, 0},   {0, 2, 1, 3},   {1, 2, 0, 0},  {1, 2, 1, 3},
        {11, 2, 0, 4},  {11, 2, 1, 22}, {23, 2, 1, 28}, {25, 2, 0, 23}, {25, 2, 1, 28}, {28, 2, 0, 23},
        {28, 2, 1, 29}, {29, 2, 1, 29}, {29, 2, 0, 28}, {23, 2, 0, 22},
        /* Words are "e\u0301" 0-3 and "don't" 23-28; the family, the spaces and the full stop are none. */
        {0, 3, 1, 23},  {3, 3, 1, 23},  {11, 3, 1, 23}, {23, 3, 1, 29}, {29, 3, 0, 23}, {25, 3, 0, 23}, {23, 3, 0, 0}, {0, 3, 0, 0},
        {0, 4, 1, 3},   {3, 4, 1, 28},  {25, 4, 1, 28}, {28, 4, 1, 29}, {29, 4, 0, 28}, {28, 4, 0, 3},  {3, 4, 0, 0},  {29, 4, 1, 29}};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        at = 99;
        EXPECT(nl_doc_boundary(ctx, doc, 0, cases[i].from, cases[i].kind, cases[i].dir, &at), NL_OK);
        if (at != cases[i].want) printf("  boundary case %zu: %llu\n", i, (unsigned long long)at);
        TRUE(at == cases[i].want);
    }
    at = 99;
    EXPECT(nl_doc_boundary(ctx, doc, 0, 2, 1, 1, &at), NL_E_RANGE); /* inside U+0301 */
    TRUE(at == 0);
    EXPECT(nl_doc_boundary(ctx, doc, 0, 30, 1, 0, &at), NL_E_RANGE);
    EXPECT(nl_doc_boundary(ctx, doc, 0, UINT64_MAX, 2, 0, &at), NL_E_RANGE);
    EXPECT(nl_doc_boundary(ctx, doc, 1, 0, 1, 1, &at), NL_E_RANGE);
    EXPECT(nl_doc_boundary(ctx, doc, 0, 0, 0, 1, &at), NL_E_INVALID_ARG);
    EXPECT(nl_doc_boundary(ctx, doc, 0, 0, 5, 1, &at), NL_E_INVALID_ARG);
    EXPECT(nl_doc_boundary(ctx, doc, 0, 0, 1, 2, &at), NL_E_INVALID_ARG);
    EXPECT(nl_doc_boundary(ctx, doc, 0, 0, 1, 1, NULL), NL_E_INVALID_ARG);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    doc = doc_with(ctx, "", 0);
    for (uint32_t k = 1; k <= 4; k++)
        for (uint32_t dir = 0; dir <= 1; dir++) {
            at = 99;
            EXPECT(nl_doc_boundary(ctx, doc, 0, 0, k, dir, &at), NL_OK);
            TRUE(at == 0);
        }
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

static size_t count_of(const char *s, const char *part) {
    size_t n = 0;
    for (; (s = strstr(s, part)); s += strlen(part)) n++;
    return n;
}

static uint64_t number_after(const char *s, const char *key) {
    const char *at = strstr(s, key);
    return at ? strtoull(at + strlen(key), NULL, 10) : UINT64_MAX;
}

static uint64_t length_of(uint64_t ctx, uint64_t doc, uint64_t para);

static char *range_of(uint64_t ctx, uint64_t doc, uint32_t width, uint64_t from, uint64_t to) {
    uint64_t buf = 0;
    EXPECT(nl_doc_layout_range(ctx, doc, width, from, to, &buf), NL_OK);
    return text_of(ctx, buf, NULL);
}

static void test_layout_range(uint64_t ctx) {
    char text[1000];
    for (int i = 0; i < 200; i++) memcpy(text + 5 * i, "line\n", 5);
    uint64_t doc = doc_with(ctx, text, 999), buf = 9, txn = 0;
    const uint64_t page = 792000, top = 72000, line = 13428; /* 48 lines on a page */
    char *a = range_of(ctx, doc, 612000, 0, page);
    TRUE(count_of(a, "\"para\":") == 48 && number_after(a, "\"pages\":") == 5 && number_after(a, "\"total_h\":") == 5 * page);
    uint64_t rev = number_after(a, "\"rev\":");
    free(a);
    a = range_of(ctx, doc, 612000, page + top + line, page + top + 2 * line); /* one line exactly */
    TRUE(count_of(a, "\"para\":") == 1 && number_after(a, "\"para\":") == 49 && number_after(a, "\"y\":") == page + top + line);
    TRUE(number_after(a, "\"rev\":") == rev);
    free(a);
    a = range_of(ctx, doc, 612000, page + top + line - 1, page + top + 2 * line + 1); /* and its neighbours */
    TRUE(count_of(a, "\"para\":") == 3);
    free(a);
    a = range_of(ctx, doc, 612000, 5 * page, UINT64_MAX);
    TRUE(count_of(a, "\"para\":") == 0 && strstr(a, "\"lines\":[],\"blocks\":[]") && number_after(a, "\"pages\":") == 5);
    free(a);
    a = range_of(ctx, doc, 612000, top + 1, top + 1);
    TRUE(count_of(a, "\"para\":") == 0);
    free(a);
    EXPECT(nl_doc_layout_range(ctx, doc, 612000, 2, 1, &buf), NL_E_INVALID_ARG);
    TRUE(buf == 0);
    EXPECT(nl_doc_layout_range(ctx, doc, 35999, 0, 1, &buf), NL_E_RANGE);
    EXPECT(nl_doc_layout_range(ctx, doc, 612000, 0, 1, NULL), NL_E_INVALID_ARG);

    /* An edit on the first page moves the lines of the others and changes the revision. */
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 3, 0, B("new\n"), 4), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    a = range_of(ctx, doc, 612000, page, page + top + line);
    TRUE(number_after(a, "\"para\":") == 48 && number_after(a, "\"rev\":") != rev);
    free(a);

    /* The whole range holds the lines of the full layout, byte for byte. */
    a = range_of(ctx, doc, 612000, 0, UINT64_MAX);
    EXPECT(nl_doc_layout(ctx, doc, 612000, &buf), NL_OK);
    char *full = text_of(ctx, buf, NULL);
    TRUE(strcmp(strstr(a, "\"lines\":"), strstr(full, "\"lines\":")) == 0);
    free(a);
    free(full);

    /* One call deletes a selection over many paragraphs: from (1, 2) to (100, 1). */
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_delete_text(ctx, txn, 1, 2, (4 - 2) + (3 + 1) + 97 * (4 + 1) + 1 + 1), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    uint64_t n = 0;
    EXPECT(nl_doc_paragraph_count(ctx, doc, &n), NL_OK);
    TRUE(n == 201 - 99 && para_is(ctx, doc, 0, "line") && para_is(ctx, doc, 1, "liine") && para_is(ctx, doc, 2, "line"));
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

/* BA-01, LR-002: a paragraph wider than 2^32 milli-points. */
/* A commit that the core itself refuses, in every build: joining the first two paragraphs of this file would need one
 * attribute more than its XML reader takes. */
static void test_refused_commit(uint64_t ctx, const char *corpus) {
    size_t len = 0;
    uint64_t doc = 0, txn = 0, buf = 0, n = 0;
    uint32_t flag = 1;
    uint8_t *d = read_file(corpus, "../refused-commit.docx", &len);
    EXPECT(nl_doc_open_docx(ctx, d, len, &doc), NL_OK);
    free(d);
    uint64_t first = length_of(ctx, doc, 0);
    /* A step to redo, which must survive. */
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 2, 0, B("x"), 1), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_undo(ctx, doc, &flag), NL_OK);
    char *before = range_of(ctx, doc, 0, 0, 1000000);
    for (int i = 0; i < 2; i++) {
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, 2, 0, B("more "), 5), NL_OK);
        EXPECT(nl_txn_delete_text(ctx, txn, 0, first, 1), NL_OK);
        EXPECT(nl_doc_paragraph_count(ctx, doc, &n), NL_OK);
        TRUE(n == 2);
        EXPECT(nl_txn_commit(ctx, txn), NL_E_UNSUPPORTED);
        TRUE(last_error_has(ctx, "This change can't be saved correctly, so it was not made. Nothing was changed."));
        EXPECT(nl_txn_abort(ctx, txn), NL_E_TXN_STATE);
        EXPECT(nl_doc_paragraph_count(ctx, doc, &n), NL_OK);
        TRUE(n == 3 && length_of(ctx, doc, 0) == first && para_is(ctx, doc, 2, "Every other edit works."));
        EXPECT(nl_doc_is_dirty(ctx, doc, &flag), NL_OK);
        TRUE(flag == 0);
    }
    char *after = range_of(ctx, doc, 0, 0, 1000000);
    /* Only the revision differs. */
    TRUE(strcmp(strstr(before, "\"lines\""), strstr(after, "\"lines\"")) == 0);
    free(before);
    free(after);
    EXPECT(nl_doc_redo(ctx, doc, &flag), NL_OK);
    TRUE(flag == 1 && para_is(ctx, doc, 2, "xEvery other edit works."));
    /* Any other edit is fine, also in the paragraph that cannot be joined. */
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 1, 3, B("\n"), 1), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

/* What typing into an empty line gives is the same after saving and opening again. */
static void test_empty_line_format(uint64_t ctx) {
    uint64_t doc = doc_with(ctx, "head", 4), txn = 0, buf = 0, again = 0;
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_set_format(ctx, txn, 0, 0, 4, 7, NL_FORMAT_BOLD | NL_FORMAT_ITALIC), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 4, B("\n"), 1), NL_OK);
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 0, 4), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    size_t len = 0;
    char *file = text_of(ctx, buf, &len);
    EXPECT(nl_doc_open_docx(ctx, (const uint8_t *)file, len, &again), NL_OK);
    for (int i = 0; i < 2; i++) {
        char *json = range_of(ctx, i ? again : doc, 0, 0, 1000000);
        TRUE(count_of(json, "\"text\":\"\"") == 2 && count_of(json, "\"b\":1,\"i\":1,\"u\":0") == 2);
        free(json);
    }
    EXPECT(nl_txn_begin(ctx, again, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 1, 0, B("x"), 1), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    char *json = range_of(ctx, again, 0, 0, 1000000);
    TRUE(count_of(json, "\"text\":\"x\"") == 1 && count_of(json, "\"b\":1,\"i\":1,\"u\":0") == 2);
    free(json);
    free(file);
    EXPECT(nl_doc_close(ctx, again), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

static void test_endless_line(uint64_t ctx) {
    const size_t n = 2000000;
    const uint32_t widths[] = {36000, 612000, 100000000};
    char *s = malloc(n);
    memset(s, ' ', n);
    s[0] = 'a';
    uint64_t doc = doc_with(ctx, s, n), buf = 0, copy = 0;
    size_t len = 0;
    free(s);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    s = text_of(ctx, buf, &len);
    EXPECT(nl_doc_open_docx(ctx, (uint8_t *)s, len, &copy), NL_OK);
    free(s);
    for (int i = 0; i < 3; i++) {
        EXPECT(nl_doc_layout(ctx, doc, widths[i], &buf), NL_OK);
        EXPECT(nl_buf_free(ctx, buf), NL_OK);
        EXPECT(nl_doc_layout(ctx, copy, widths[i], &buf), NL_OK);
        EXPECT(nl_buf_free(ctx, buf), NL_OK);
    }
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_doc_close(ctx, copy), NL_OK);
}

/* ---- Paragraphs over the size limit (docs/BRIDGE.md, "Very long paragraphs") ---- */

static void put(uint8_t **at, uint64_t v, int bytes) { while (bytes--) { *(*at)++ = (uint8_t)v; v >>= 8; } }

/* Opens a document of plain paragraphs with these numbers of letters. No edit makes a paragraph over the limit,
 * so the file is written here: a ZIP archive without compression. */
static uint64_t open_long(uint64_t ctx, const size_t *letters, int paragraphs) {
    static const char *const names[] = {"[Content_Types].xml", "_rels/.rels", "word/document.xml"};
    const char *types = "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" "
        "ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Override PartName=\"/word/document.xml\" "
        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/></Types>";
    const char *rels = "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"r1\" "
        "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>";
    size_t room = 400;
    for (int i = 0; i < paragraphs; i++) room += letters[i] + 60;
    char *body = malloc(room), *b = body;
    b += sprintf(b, "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>");
    for (int i = 0; i < paragraphs; i++) {
        b += sprintf(b, "<w:p><w:r><w:t>");
        memset(b, 'a', letters[i]);
        b += letters[i];
        b += sprintf(b, "</w:t></w:r></w:p>");
    }
    b += sprintf(b, "</w:body></w:document>");
    const char *parts[] = {types, rels, body};
    uint8_t *file = malloc(room + 3000), *at = file, list[400], *l = list;
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(parts[i]), name = strlen(names[i]), offset = (size_t)(at - file);
        uint32_t crc = ~0u;
        for (size_t k = 0; k < n; k++) {
            crc ^= (uint8_t)parts[i][k];
            for (int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
        }
        for (int central = 0; central <= 1; central++) {
            uint8_t **to = central ? &l : &at;
            put(to, central ? 0x02014b50 : 0x04034b50, 4);
            if (central) put(to, 20, 2);
            put(to, 20, 2);        /* version needed */
            put(to, 0, 4);         /* flags, stored */
            put(to, 0x00210000, 4); /* 1980-01-01 */
            put(to, ~crc, 4);
            put(to, n, 4);
            put(to, n, 4);
            put(to, name, 2);
            put(to, 0, 2);
            if (central) { put(to, 0, 6); put(to, 0, 4); put(to, offset, 4); }
            memcpy(*to, names[i], name);
            *to += name;
        }
        memcpy(at, parts[i], n);
        at += n;
    }
    size_t start = (size_t)(at - file), size = (size_t)(l - list);
    memcpy(at, list, size);
    at += size;
    put(&at, 0x06054b50, 4);
    put(&at, 0, 4);
    put(&at, 3, 2);
    put(&at, 3, 2);
    put(&at, size, 4);
    put(&at, start, 4);
    put(&at, 0, 2);
    uint64_t doc = 0;
    EXPECT(nl_doc_open_docx(ctx, file, (size_t)(at - file), &doc), NL_OK);
    free(file);
    free(body);
    return doc;
}

static uint64_t length_of(uint64_t ctx, uint64_t doc, uint64_t para) {
    uint64_t buf = 0, n = 0;
    EXPECT(nl_doc_paragraph_text(ctx, doc, para, &buf), NL_OK);
    EXPECT(nl_buf_len(ctx, buf, &n), NL_OK);
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    return n;
}

enum { TYPE, ERASE, BOLD };
/* One edit in a transaction of its own. If it is accepted, the document must have `count` paragraphs, save, and go
 * back with undo; if it is refused, nothing may have changed. */
static void one_edit(uint64_t ctx, uint64_t doc, int what, uint64_t para, uint64_t at, const char *text, uint64_t len, int32_t want, uint64_t count) {
    uint64_t txn = 0, before = 0, now = 0, buf = 0, long_before = length_of(ctx, doc, para);
    uint32_t did = 0, dirty = 1;
    EXPECT(nl_doc_paragraph_count(ctx, doc, &before), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    if (what == TYPE) EXPECT(nl_txn_insert_text(ctx, txn, para, at, (const uint8_t *)text, strlen(text)), want);
    if (what == ERASE) EXPECT(nl_txn_delete_text(ctx, txn, para, at, len), want);
    if (what == BOLD) EXPECT(nl_txn_set_format(ctx, txn, para, at, len, NL_FORMAT_BOLD, NL_FORMAT_BOLD), want);
    if (want) TRUE(last_error_has(ctx, "too long"));
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_paragraph_count(ctx, doc, &now), NL_OK);
    TRUE(now == (want ? before : count));
    if (!want) {
        EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
        EXPECT(nl_buf_free(ctx, buf), NL_OK);
        EXPECT(nl_doc_undo(ctx, doc, &did), NL_OK);
        TRUE(did == 1);
    }
    EXPECT(nl_doc_is_dirty(ctx, doc, &dirty), NL_OK);
    TRUE(dirty == 0);
    TRUE(length_of(ctx, doc, para) == long_before);
}

/* SEC-24. Only a paragraph that gets text or is formatted must be short enough afterwards; splitting and deleting
 * always work. docs/BRIDGE.md has this table. */
static void test_long_paragraphs(uint64_t ctx) {
    const int32_t no = NL_E_UNSUPPORTED;
    const uint64_t most = 3145720; /* bytes of plain text in one run: 3 MiB less 8 */
    const size_t one[] = {4000000}, two[] = {2000000, 2000000}, giant[] = {7000000};
    uint64_t doc = open_long(ctx, one, 1);
    /* Typing and formatting leave it too long. */
    one_edit(ctx, doc, TYPE, 0, 2000000, "x", 0, no, 0);
    one_edit(ctx, doc, BOLD, 0, 100, NULL, 5, no, 0);
    /* Backspace and Enter work anywhere. */
    one_edit(ctx, doc, ERASE, 0, 100, NULL, 1, NL_OK, 1);
    one_edit(ctx, doc, ERASE, 0, 0, NULL, 4000000, NL_OK, 1);
    one_edit(ctx, doc, TYPE, 0, 100, "\n", 0, NL_OK, 2);
    one_edit(ctx, doc, TYPE, 0, 3999900, "\n", 0, NL_OK, 2);
    one_edit(ctx, doc, TYPE, 0, 2000000, "\n", 0, NL_OK, 2);
    one_edit(ctx, doc, TYPE, 0, 100, "\n\n\n", 0, NL_OK, 4);
    /* Lines with text: each part that gets some must be short enough, the others need not. */
    one_edit(ctx, doc, TYPE, 0, 2000000, "x\ny\nz", 0, NL_OK, 3);
    one_edit(ctx, doc, TYPE, 0, 100, "x\n", 0, NL_OK, 2);
    one_edit(ctx, doc, TYPE, 0, 100, "\nx", 0, no, 0);
    one_edit(ctx, doc, TYPE, 0, 3999900, "\nx", 0, NL_OK, 2);
    one_edit(ctx, doc, TYPE, 0, 3999900, "x\n", 0, no, 0);
    /* To the byte: the first part gets the x. */
    one_edit(ctx, doc, TYPE, 0, most - 1, "x\n", 0, NL_OK, 2);
    one_edit(ctx, doc, TYPE, 0, most, "x\n", 0, no, 0);
    /* After one split in the same transaction both halves are ordinary. */
    uint64_t txn = 0;
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 7, (const uint8_t *)"x", 1), no);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 2000000, (const uint8_t *)"\n", 1), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 7, (const uint8_t *)"x", 1), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 1, 7, (const uint8_t *)"x", 1), NL_OK);
    EXPECT(nl_txn_abort(ctx, txn), NL_OK);
    TRUE(length_of(ctx, doc, 0) == 4000000);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);

    /* Joining may make a long one. */
    doc = open_long(ctx, two, 2);
    one_edit(ctx, doc, TYPE, 0, 100, "x", 0, NL_OK, 2);
    one_edit(ctx, doc, ERASE, 0, 2000000, NULL, 1, NL_OK, 1);
    one_edit(ctx, doc, ERASE, 0, 0, NULL, 4000001, NL_OK, 1);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 1, UINT64_MAX), NL_E_RANGE);
    EXPECT(nl_txn_delete_text(ctx, txn, 1, 1, UINT64_MAX), NL_E_RANGE);
    EXPECT(nl_txn_set_format(ctx, txn, 0, 1, UINT64_MAX, 1, 1), NL_E_RANGE);
    EXPECT(nl_txn_abort(ctx, txn), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_delete_text(ctx, txn, 0, 2000000, 1), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 7, (const uint8_t *)"x", 1), no);
    EXPECT(nl_txn_abort(ctx, txn), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);

    /* Split in halves until every part can be typed in. */
    doc = open_long(ctx, giant, 1);
    uint64_t count = 1, total = 0;
    for (uint64_t i = 0, tries = 0; i < count && tries < 100; tries++) {
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        int32_t st = nl_check(nl_txn_insert_text(ctx, txn, i, 0, (const uint8_t *)"x", 1));
        if (st) {
            TRUE(st == no);
            EXPECT(nl_txn_insert_text(ctx, txn, i, length_of(ctx, doc, i) / 2, (const uint8_t *)"\n", 1), NL_OK);
        } else i++;
        EXPECT(nl_txn_commit(ctx, txn), NL_OK);
        EXPECT(nl_doc_paragraph_count(ctx, doc, &count), NL_OK);
    }
    TRUE(count == 4);
    for (uint64_t i = 0; i < count; i++) total += length_of(ctx, doc, i);
    TRUE(total == 7000004);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);

    /* An insertion into an ordinary paragraph, to the byte. */
    char *s = malloc(most + 1);
    memset(s, 'a', most + 1);
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, (const uint8_t *)s, most + 1), no);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, (const uint8_t *)s, most), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    free(s);
}

static uint64_t shared_ctx;

static void other_thread(void *entered) {
    uint64_t doc = 0;
    if (entered) blood_thread_enter();
    EXPECT(nl_doc_new(shared_ctx, &doc), NL_E_THREAD);
    EXPECT(nl_ctx_free(shared_ctx), NL_E_THREAD);
    EXPECT(nl_ctx_free(12345), NL_E_INVALID_HANDLE);
    /* A thread can have a context of its own. */
    uint64_t own = 0;
    EXPECT(nl_ctx_new(1, 0, &own), NL_OK);
    EXPECT(nl_doc_new(own, &doc), NL_OK);
    EXPECT(nl_ctx_free(own), NL_OK);
    if (entered) blood_thread_leave();
}

/* Open a corpus file. */
static uint64_t open_file(uint64_t ctx, const char *corpus, const char *name) {
    size_t len = 0;
    uint64_t doc = 0;
    uint8_t *d = read_file(corpus, name, &len);
    EXPECT(nl_doc_open_docx(ctx, d, len, &doc), NL_OK);
    free(d);
    return doc;
}

/* Save `doc` and open the result. */
static uint64_t saved_again(uint64_t ctx, uint64_t doc) {
    uint64_t buf = 0, again = 0;
    size_t len = 0;
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    char *s = text_of(ctx, buf, &len);
    EXPECT(nl_doc_open_docx(ctx, (const uint8_t *)s, len, &again), NL_OK);
    free(s);
    return again;
}

static int report_has(uint64_t ctx, uint64_t doc, const char *part) {
    uint64_t buf = 0;
    EXPECT(nl_doc_fidelity_report(ctx, doc, &buf), NL_OK);
    char *s = text_of(ctx, buf, NULL);
    int has = strstr(s, part) != NULL;
    free(s);
    return has;
}

/* FF-013: white space counts wherever xml:space says so, on the text or on anything around it. */
static void test_inherited_space(uint64_t ctx, const char *corpus) {
    const struct { const char *file; uint64_t para; } cases[] = {
        {"20-space-document.docx", 0}, {"21-space-inherited.docx", 0}, {"21-space-inherited.docx", 1}};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        uint64_t doc = open_file(ctx, corpus, cases[i].file), p = cases[i].para, txn = 0;
        TRUE(para_is(ctx, doc, p, "Total: 100 EUR"));
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        EXPECT(nl_txn_set_format(ctx, txn, p, 0, 5, NL_FORMAT_ITALIC, NL_FORMAT_ITALIC), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, p, 7, B("\n"), 1), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, p + 1, 3, B("\n"), 1), NL_OK);
        EXPECT(nl_txn_commit(ctx, txn), NL_OK);
        uint64_t again = saved_again(ctx, doc);
        TRUE(para_is(ctx, again, p, "Total: ") && para_is(ctx, again, p + 1, "100") && para_is(ctx, again, p + 2, " EUR"));
        EXPECT(nl_txn_begin(ctx, again, &txn), NL_OK);
        EXPECT(nl_txn_delete_text(ctx, txn, p + 1, 3, 1), NL_OK);
        EXPECT(nl_txn_delete_text(ctx, txn, p, 7, 1), NL_OK);
        EXPECT(nl_txn_commit(ctx, txn), NL_OK);
        uint64_t last = saved_again(ctx, again);
        TRUE(para_is(ctx, last, p, "Total: 100 EUR"));
        EXPECT(nl_doc_close(ctx, doc), NL_OK);
        EXPECT(nl_doc_close(ctx, again), NL_OK);
        EXPECT(nl_doc_close(ctx, last), NL_OK);
    }
}

/* FF-014: what is in a bound or locked content control stays, and the core says so; a prompt becomes content. */
static void test_content_controls(uint64_t ctx, const char *corpus) {
    uint64_t doc = open_file(ctx, corpus, "22-content-controls.docx"), txn = 0;
    uint32_t dirty = 1;
    const struct { uint64_t para, at, len; } inside[] = {{0, 8, 9}, {1, 9, 11}, {2, 0, 16}};
    TRUE(report_has(ctx, doc, "{\"construct\":\"w:sdt-read-only\",\"count\":3,\"handling\":\"preserved-verbatim\",\"location\":\"word/document.xml\"}"));
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    for (int i = 0; i < 3; i++) {
        uint64_t p = inside[i].para, at = inside[i].at, len = inside[i].len;
        EXPECT(nl_txn_insert_text(ctx, txn, p, at + 2, B("x"), 1), NL_E_UNSUPPORTED);
        TRUE(last_error_has(ctx, "This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed."));
        EXPECT(nl_txn_insert_text(ctx, txn, p, at + 2, B("a\nb\n"), 4), NL_E_UNSUPPORTED);
        EXPECT(nl_txn_delete_text(ctx, txn, p, at, len), NL_E_UNSUPPORTED);
        EXPECT(nl_txn_set_format(ctx, txn, p, at, len, NL_FORMAT_BOLD, NL_FORMAT_BOLD), NL_E_UNSUPPORTED);
        TRUE(last_error_has(ctx, "Nothing was changed."));
    }
    /* The transaction is still open, and has nothing in it. */
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_is_dirty(ctx, doc, &dirty), NL_OK);
    TRUE(dirty == 0);
    /* Beside them, and in the prompt. */
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 8, B("on "), 3), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 2, 16, B(","), 1), NL_OK);
    EXPECT(nl_txn_delete_text(ctx, txn, 3, 7, 25), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 3, 7, B("arol"), 4), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 4, 4, B("new "), 4), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    uint64_t again = saved_again(ctx, doc);
    TRUE(para_is(ctx, again, 0, "Report: on Old Title.") && para_is(ctx, again, 1, "Customer Example Ltd pays.") && para_is(ctx, again, 3, "Name: Carol"));
    TRUE(para_is(ctx, again, 2, "Approved wording, and free text") && para_is(ctx, again, 4, "The new control stays, its text is free"));
    TRUE(report_has(ctx, again, "\"w:sdt-read-only\",\"count\":3"));
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_doc_close(ctx, again), NL_OK);
}

/* FF-015, FF-016, FF-018: Enter, delete and typing where they were refused or wrote something wrong, and what a join reports. */
static void test_odd_markup(uint64_t ctx, const char *corpus) {
    uint64_t txn = 0, doc = open_file(ctx, corpus, "23-ascii.docx");
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 5, B("\xc3\xa9"), 2), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    uint64_t again = saved_again(ctx, doc);
    TRUE(para_is(ctx, again, 0, "caf\xc3\xa9\xc3\xa9 \xe6\xbc\xa2"));
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_doc_close(ctx, again), NL_OK);

    doc = open_file(ctx, corpus, "24-run-names.docx");
    for (uint64_t p = 5; p-- > 0;) {
        uint64_t len = length_of(ctx, doc, p);
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, p, len, B("\n"), 1), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, p, 0, B("\n"), 1), NL_OK);
        EXPECT(nl_txn_commit(ctx, txn), NL_OK);
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        EXPECT(nl_txn_delete_text(ctx, txn, p + 1, 0, len), NL_OK);
        EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    }
    again = saved_again(ctx, doc);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_doc_close(ctx, again), NL_OK);

    doc = open_file(ctx, corpus, "25-tracked-ends.docx");
    TRUE(report_has(ctx, doc, "\"content_loss\":false"));
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 2, 7, B("\n"), 1), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    TRUE(report_has(ctx, doc, "\"construct\":\"w:del\",\"count\":1,") && report_has(ctx, doc, "\"content_loss\":false"));
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_delete_text(ctx, txn, 1, 10, 1), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    TRUE(report_has(ctx, doc, "{\"construct\":\"w:pPrChange\",\"count\":1,\"handling\":\"dropped-on-edit\",\"location\":\"word/document.xml\"}"));
    TRUE(report_has(ctx, doc, "\"construct\":\"w:del\",\"count\":1,") && report_has(ctx, doc, "\"content_loss\":true"));
    EXPECT(nl_doc_close(ctx, doc), NL_OK);

    /* More tracked changes on a line break than the format has: a box that says so, between paragraphs that can be edited. */
    doc = open_file(ctx, corpus, "26-crowded-end.docx");
    TRUE(para_is(ctx, doc, 0, "before") && para_is(ctx, doc, 1, "after"));
    uint64_t buf = 0;
    EXPECT(nl_doc_layout(ctx, doc, 0, &buf), NL_OK);
    char *s = text_of(ctx, buf, NULL);
    TRUE(strstr(s, "\"label\":\"Paragraph \xe2\x80\x94 not editable in this version\"") != NULL);
    free(s);
    TRUE(report_has(ctx, doc, "{\"construct\":\"w:p\",\"count\":1,\"handling\":\"placeholder-rendered\",\"location\":\"word/document.xml\"}"));
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 1, 0, B("and "), 4), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    again = saved_again(ctx, doc);
    TRUE(para_is(ctx, again, 1, "and after") && report_has(ctx, again, "\"construct\":\"w:p\",\"count\":1,") && report_has(ctx, again, "\"content_loss\":false"));
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
    EXPECT(nl_doc_close(ctx, again), NL_OK);
}

/* FF-019: every edit beside a prefix with two meanings can be saved. FF-020: Enter behind a locked control. */
static void test_two_meanings(uint64_t ctx, const char *corpus) {
    for (uint64_t p = 0; p < 2; p++) {
        for (int kind = 0; kind < 5; kind++) {
            uint64_t txn = 0, doc = open_file(ctx, corpus, "27-two-meanings.docx");
            EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
            if (kind == 0) EXPECT(nl_txn_insert_text(ctx, txn, p, 1, B("x"), 1), NL_OK);
            if (kind == 1) EXPECT(nl_txn_delete_text(ctx, txn, p, 1, 1), NL_OK);
            if (kind == 2) EXPECT(nl_txn_insert_text(ctx, txn, p, 1, B("\n"), 1), NL_OK);
            if (kind == 3) EXPECT(nl_txn_set_format(ctx, txn, p, 0, 2, 1, 1), NL_OK);
            if (kind == 4) EXPECT(nl_txn_delete_text(ctx, txn, p, 0, 2), NL_OK);
            EXPECT(nl_txn_commit(ctx, txn), NL_OK);
            uint64_t again = saved_again(ctx, doc);
            const char *const first[] = {p ? "exf" : "cxd", p ? "e" : "c", p ? "e" : "c", p ? "ef" : "cd", ""};
            TRUE(para_is(ctx, again, p, first[kind]) && para_is(ctx, again, kind == 2 ? 3 : 2, "end"));
            EXPECT(nl_doc_close(ctx, again), NL_OK);
            EXPECT(nl_doc_close(ctx, doc), NL_OK);
        }
    }
    uint64_t txn = 0, doc = open_file(ctx, corpus, "28-locked-nested.docx");
    for (uint64_t at = 0; at <= 3; at++) {
        int edge = at == 0 || at == 3;
        uint32_t did = 0;
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, 0, at, B("\n"), 1), edge ? NL_OK : NL_E_UNSUPPORTED);
        EXPECT(nl_txn_commit(ctx, txn), NL_OK);
        if (!edge) continue;
        uint64_t again = saved_again(ctx, doc);
        TRUE(para_is(ctx, again, 0, at ? "Old" : "") && para_is(ctx, again, 1, at ? "" : "Old") && para_is(ctx, again, 2, "end"));
        TRUE(report_has(ctx, again, "\"construct\":\"w:sdt-read-only\",\"count\":1,"));
        EXPECT(nl_doc_close(ctx, again), NL_OK);
        EXPECT(nl_doc_undo(ctx, doc, &did), NL_OK);
        TRUE(did == 1 && para_is(ctx, doc, 0, "Old") && para_is(ctx, doc, 1, "end"));
    }
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

/* LR-010, CM-07: layout, report and saved bytes of every corpus file after an edit, as one number that must
 * be the same on every platform; run_tests.sh and android.sh compare it. */
static void print_digest(uint64_t ctx, const char *corpus) {
    static const char *const names[] = {
        "01-plain-text.docx", "02-formatted-runs.docx", "03-table.docx", "04-footnotes.docx", "05-hyperlink-field.docx",
        "06-tracked-changes.docx", "07-image.docx", "08-unicode.docx", "09-empty.docx", "10-macros.docm", "11-structure.docx",
        "12-default-namespace.docx", "13-namespaces.docx", "14-default-no-prefix.docx", "15-container-ids.docx",
        "16-page-breaks.docx", "17-complex-script.docx", "18-scopes.docx"};
    uint64_t hash = 0xcbf29ce484222325ULL, total = 0;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        size_t len = 0;
        uint64_t doc = 0, txn = 0, buf[3] = {0};
        uint8_t *d = read_file(corpus, names[i], &len);
        EXPECT(nl_doc_open_docx(ctx, d, len, &doc), NL_OK);
        free(d);
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("Edited \xe6\xbc\xa2, a\nnew line. "), 24), NL_OK);
        EXPECT(nl_txn_commit(ctx, txn), NL_OK);
        EXPECT(nl_doc_layout(ctx, doc, 200000, &buf[0]), NL_OK);
        EXPECT(nl_doc_fidelity_report(ctx, doc, &buf[1]), NL_OK);
        EXPECT(nl_doc_save_docx(ctx, doc, &buf[2]), NL_OK);
        for (int k = 0; k < 3; k++) {
            char *s = text_of(ctx, buf[k], &len);
            for (size_t j = 0; j < len; j++) hash = (hash ^ (uint8_t)s[j]) * 0x100000001b3ULL;
            total += len;
            free(s);
        }
        EXPECT(nl_doc_close(ctx, doc), NL_OK);
    }
    printf("digest of layouts, reports and saved files: %016llx (%llu bytes)\n", (unsigned long long)hash, (unsigned long long)total);
}

static volatile int hammering;
static uint64_t shared_doc;

static void hammer(void *bad) {
    uint64_t n = 0;
    blood_thread_enter();
    while (hammering)
        if (nl_check(nl_doc_paragraph_count(shared_ctx, shared_doc, &n)) != NL_E_THREAD || n != 0) ++*(int *)bad;
    blood_thread_leave();
}

/* BA-04: calls from foreign threads never disturb the owner. */
static void test_contention(uint64_t ctx) {
    Thread t[4];
    int bad[4] = {0}, owner = 0;
    uint64_t n = 0, doc = 0;
    shared_ctx = ctx;
    EXPECT(nl_doc_new(ctx, &shared_doc), NL_OK);
    hammering = 1;
    for (int i = 0; i < 4; i++) { t[i].run = hammer; t[i].arg = &bad[i]; start_thread(&t[i]); }
    for (int i = 0; i < 1000000; i++) owner += nl_check(nl_doc_paragraph_count(ctx, shared_doc, &n)) != NL_OK || n != 1;
    for (int i = 0; i < 200; i++) owner += nl_check(nl_doc_new(ctx, &doc)) != NL_OK || nl_check(nl_doc_close(ctx, doc)) != NL_OK;
    hammering = 0;
    for (int i = 0; i < 4; i++) join_thread(&t[i]);
    TRUE(owner == 0);
    TRUE(bad[0] + bad[1] + bad[2] + bad[3] == 0);
    EXPECT(nl_doc_close(ctx, shared_doc), NL_OK);
}

static void orphan(void *unused) {
    (void)unused;
    blood_thread_enter();
    EXPECT(nl_ctx_new(1, 0, &shared_ctx), NL_OK);
    EXPECT(nl_doc_new(shared_ctx, &shared_doc), NL_OK);
    blood_thread_leave();
}
static void stranger(void *unused) {
    (void)unused;
    blood_thread_enter();
    uint64_t n = 0;
    EXPECT(nl_doc_paragraph_count(shared_ctx, shared_doc, &n), NL_E_THREAD);
    EXPECT(nl_ctx_free(shared_ctx), NL_E_THREAD);
    blood_thread_leave();
}

/* BA-05: a thread that gets the system id of an ended one does not inherit its context. The contexts
 * stay behind, and with them one of the few thread-specific keys each. */
static void test_ended_owner(void) {
#ifdef __ANDROID__
    const int tries = 50;
#else
    const int tries = 200;
#endif
    for (int i = 0; i < tries; i++) {
        run_thread(orphan, NULL);
        run_thread(stranger, NULL);
    }
}

static void test_threads(uint64_t ctx) {
    shared_ctx = ctx;
    run_thread(other_thread, NULL);
    run_thread(other_thread, &shared_ctx);
    uint64_t doc = 0; /* still ours, still working */
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_doc_close(ctx, doc), NL_OK);
}

#ifdef NL_TRAP_PROBE
int32_t nl_test_trap(uint64_t ctx, uint64_t index);
int32_t nl_test_failing_save(uint64_t ctx, uint64_t doc);
int32_t nl_test_failing_commit(uint64_t ctx, uint64_t doc, uint64_t txn);
int32_t nl_test_plant(uint64_t ctx, uint64_t doc);

/* FF-019 with the mistake planted again: no paragraph alone shows it, and still the commit is refused, with nothing changed. */
static void test_planted_mistake(const char *corpus) {
    uint64_t ctx = 0, txn = 0, buf = 0;
    uint32_t flag = 1;
    EXPECT(nl_ctx_new(1, NL_ABI_MINOR, &ctx), NL_OK);
    uint64_t doc = open_file(ctx, corpus, "27-two-meanings.docx");
    TRUE(nl_test_plant(ctx, doc) == NL_OK && blood_last_trap_code() == 0);
    for (int kind = 0; kind < 4; kind++) {
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        if (kind == 0) EXPECT(nl_txn_insert_text(ctx, txn, 0, 1, B("x"), 1), NL_OK);
        if (kind == 1) EXPECT(nl_txn_insert_text(ctx, txn, 0, 1, B("\n"), 1), NL_OK);
        if (kind == 2) EXPECT(nl_txn_delete_text(ctx, txn, 0, 0, 2), NL_OK);
        if (kind == 3) EXPECT(nl_txn_set_format(ctx, txn, 0, 0, 2, 1, 1), NL_OK);
        EXPECT(nl_txn_commit(ctx, txn), NL_E_UNSUPPORTED);
        TRUE(last_error_has(ctx, "This change can't be saved correctly, so it was not made. Nothing was changed."));
        TRUE(para_is(ctx, doc, 0, "cd") && para_is(ctx, doc, 1, "ef"));
        EXPECT(nl_doc_is_dirty(ctx, doc, &flag), NL_OK);
        TRUE(flag == 0);
        EXPECT(nl_txn_abort(ctx, txn), NL_E_TXN_STATE);
        EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
        EXPECT(nl_buf_free(ctx, buf), NL_OK);
    }
    EXPECT(nl_ctx_free(ctx), NL_OK);
}

/* A commit whose result could not be saved undoes the transaction and closes it. */
static void test_failed_commit(void) {
    uint64_t ctx = 0, doc = 0, txn = 0, buf = 0;
    uint32_t flag = 1;
    EXPECT(nl_ctx_new(1, 0, &ctx), NL_OK);
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("one"), 3), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_undo(ctx, doc, &flag), NL_OK);
    for (int i = 0; i < 3; i++) {
        EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
        EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("a\nb"), 3), NL_OK);
        TRUE(nl_test_failing_commit(ctx, doc, txn) == NL_E_UNSUPPORTED && blood_last_trap_code() == 0);
        TRUE(last_error_has(ctx, "This change can't be saved correctly, so it was not made. Nothing was changed."));
        TRUE(para_is(ctx, doc, 0, ""));
        EXPECT(nl_doc_is_dirty(ctx, doc, &flag), NL_OK);
        TRUE(flag == 0);
        /* It is closed: no abort is needed, and none is possible. */
        EXPECT(nl_txn_abort(ctx, txn), NL_E_TXN_STATE);
        EXPECT(nl_txn_commit(ctx, txn), NL_E_TXN_STATE);
        EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
        EXPECT(nl_buf_free(ctx, buf), NL_OK);
    }
    EXPECT(nl_doc_redo(ctx, doc, &flag), NL_OK);
    TRUE(flag == 1 && para_is(ctx, doc, 0, "one"));
    EXPECT(nl_ctx_free(ctx), NL_OK);
}

/* NL_E_INTERNAL without a trap: nothing is lost, and everything goes on working. */
static void test_failed_save(void) {
    uint64_t ctx = 0, doc = 0, other = 0, txn = 0, buf = 0, again = 0;
    uint32_t flag = 0;
    size_t len = 0;
    EXPECT(nl_ctx_new(1, 0, &ctx), NL_OK);
    EXPECT(nl_doc_new(ctx, &doc), NL_OK);
    EXPECT(nl_doc_new(ctx, &other), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 0, 0, B("one\ntwo"), 7), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    for (int i = 0; i < 3; i++) {
        TRUE(nl_test_failing_save(ctx, doc) == NL_E_INTERNAL && blood_last_trap_code() == 0);
        TRUE(last_error_has(ctx, "It is still open with all your changes."));
        EXPECT(nl_doc_mark_saved(ctx, doc), NL_E_INVALID_ARG); /* a failed save saved nothing */
        EXPECT(nl_doc_is_dirty(ctx, doc, &flag), NL_OK);
        TRUE(flag == 1);
        TRUE(para_is(ctx, doc, 0, "one") && para_is(ctx, doc, 1, "two"));
    }
    EXPECT(nl_doc_undo(ctx, doc, &flag), NL_OK);
    EXPECT(nl_doc_redo(ctx, doc, &flag), NL_OK);
    EXPECT(nl_txn_begin(ctx, doc, &txn), NL_OK);
    EXPECT(nl_txn_insert_text(ctx, txn, 1, 3, B("!"), 1), NL_OK);
    EXPECT(nl_txn_commit(ctx, txn), NL_OK);
    EXPECT(nl_doc_layout(ctx, doc, 0, &buf), NL_OK);
    EXPECT(nl_buf_free(ctx, buf), NL_OK);
    EXPECT(nl_doc_save_docx(ctx, doc, &buf), NL_OK);
    EXPECT(nl_doc_mark_saved(ctx, doc), NL_OK);
    char *file = text_of(ctx, buf, &len);
    EXPECT(nl_doc_open_docx(ctx, (uint8_t *)file, len, &again), NL_OK);
    TRUE(para_is(ctx, again, 0, "one") && para_is(ctx, again, 1, "two!"));
    free(file);
    EXPECT(nl_doc_close(ctx, other), NL_OK);
    EXPECT(nl_ctx_free(ctx), NL_OK);
}

static void test_trap(void) {
    uint64_t ctx = 0, sound = 0, doc = 0;
    EXPECT(nl_ctx_new(1, 0, &ctx), NL_OK);
    EXPECT(nl_ctx_new(1, 0, &sound), NL_OK);
    EXPECT(nl_test_trap(ctx, 0), NL_OK);
    int32_t raw = nl_test_trap(ctx, 5);
    TRUE(raw == 0 && blood_last_trap_code() != 0 && blood_last_trap_msg() != NULL);
    TRUE(nl_check(raw) == NL_E_TRAP);
    printf("trap probe: status %d, trap code %d, message \"%s\"\n", raw, blood_last_trap_code(), blood_last_trap_msg());
    TRUE(nl_doc_new(ctx, &doc) == NL_E_TRAP && blood_last_trap_code() == 0); /* the context is lost, and says so */
    EXPECT(nl_ctx_free(ctx), NL_OK);
    EXPECT(nl_ctx_free(ctx), NL_E_INVALID_HANDLE);
    EXPECT(nl_doc_new(sound, &doc), NL_OK); /* others are not affected */
    EXPECT(nl_ctx_free(sound), NL_OK);
}
#endif

int main(int argc, char **argv) {
    const char *corpus = argc > 1 ? argv[1] : "tests/corpus/docx";
    uint64_t ctx = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    test_version_and_context();
    test_status_texts();
    EXPECT(nl_ctx_new(NL_ABI_MAJOR, NL_ABI_MINOR, &ctx), NL_OK);
    test_buffers(ctx);
    test_handles_are_typed_and_scoped(ctx);
    test_documents(ctx, corpus);
    test_transactions(ctx);
    test_layout_and_commands(ctx);
    test_boundaries(ctx);
    test_layout_range(ctx);
    test_empty_line_format(ctx);
    test_refused_commit(ctx, corpus);
    test_endless_line(ctx);
    test_long_paragraphs(ctx);
    test_inherited_space(ctx, corpus);
    test_content_controls(ctx, corpus);
    test_odd_markup(ctx, corpus);
    test_two_meanings(ctx, corpus);
    print_digest(ctx, corpus);
    test_threads(ctx);
    test_contention(ctx);
    EXPECT(nl_ctx_free(ctx), NL_OK);
#ifdef NL_TRAP_PROBE
    test_failed_save();
    test_failed_commit();
    test_planted_mistake(corpus);
    test_trap();
#endif
    test_ended_owner();
    printf("contract_test: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
