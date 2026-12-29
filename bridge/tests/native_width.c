/* LR-001: run widths of the core against CoreText, for composed and decomposed text in all four faces.
 * Kerning and ligatures are off and the text is composed (NFC), as docs/BRIDGE.md asks of shells:
 * Carlito has no combining marks, and CoreText then takes the whole letter from another font.
 * usage: native_width FONT_DIR */
#include "nightlife.h"

#include <CoreText/CoreText.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DO(call) do { int32_t st_ = nl_check(call); if (st_) { printf("%s = %d\n", #call, st_); exit(1); } } while (0)

static double native(CTFontRef font, const char *text, int compose) {
    int zero = 0;
    CFNumberRef off = CFNumberCreate(NULL, kCFNumberIntType, &zero);
    CFMutableStringRef s = CFStringCreateMutable(NULL, 0);
    CFStringAppendCString(s, text, kCFStringEncodingUTF8);
    if (compose) CFStringNormalize(s, kCFStringNormalizationFormC);
    const void *keys[] = {kCTFontAttributeName, kCTLigatureAttributeName, kCTKernAttributeName};
    const void *values[] = {font, off, off};
    CFDictionaryRef d = CFDictionaryCreate(NULL, keys, values, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef a = CFAttributedStringCreate(NULL, s, d);
    CTLineRef line = CTLineCreateWithAttributedString(a);
    double w = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
    CFRelease(line); CFRelease(a); CFRelease(d); CFRelease(s); CFRelease(off);
    return w;
}

static double ours(uint64_t ctx, const char *text, uint32_t format) {
    uint64_t doc = 0, txn = 0, buf = 0, len = 0;
    DO(nl_doc_new(ctx, &doc));
    DO(nl_txn_begin(ctx, doc, &txn));
    DO(nl_txn_insert_text(ctx, txn, 0, 0, (const uint8_t *)text, strlen(text)));
    DO(nl_txn_set_format(ctx, txn, 0, 0, strlen(text), 7, format));
    DO(nl_txn_commit(ctx, txn));
    DO(nl_doc_layout(ctx, doc, 100000000, &buf));
    DO(nl_buf_len(ctx, buf, &len));
    char *s = calloc(1, len + 1);
    DO(nl_buf_copy(ctx, buf, (uint8_t *)s, len));
    double w = 0;
    for (char *at = s; (at = strstr(at, "\"w\":")); at += 4)
        if (at > strstr(s, "\"runs\"")) w += strtod(at + 4, NULL) / 1000;
    free(s);
    DO(nl_buf_free(ctx, buf));
    DO(nl_doc_close(ctx, doc));
    return w;
}

int main(int argc, char **argv) {
    static const char *const faces[] = {"Regular", "Bold", "Italic", "BoldItalic"};
    static const char *const texts[] = {
        "caf\xc3\xa9", "cafe\xcc\x81", "Vi\xe1\xbb\x87t", "Vie\xcc\xa3\xcc\x82t", "Dvo\xc5\x99\xc3\xa1k", ("Dvor\xcc\x8c" "a\xcc\x81k"),
        "e\xcc\x81 cafe\xcc\x81 n\xcc\x83", "soft\xc2\xadhyphen", "zero\xe2\x80\x8bwidth\xe2\x80\x8djoiner", "Plain text, 1234."};
    int bad = 0, n = 0;
    double worst = 0, uncomposed = 0;
    uint64_t ctx = 0;
    DO(nl_ctx_new(NL_ABI_MAJOR, NL_ABI_MINOR, &ctx));
    for (uint32_t f = 0; f < 4; f++) {
        char path[4096];
        snprintf(path, sizeof path, "%s/Carlito-%s.ttf", argc > 1 ? argv[1] : "core/fonts", faces[f]);
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
        CFArrayRef list = CTFontManagerCreateFontDescriptorsFromURL(url);
        if (!list || !CFArrayGetCount(list)) { printf("no font at %s\n", path); return 2; }
        CTFontRef font = CTFontCreateWithFontDescriptor(CFArrayGetValueAtIndex(list, 0), 11, NULL);
        for (size_t i = 0; i < sizeof texts / sizeof *texts; i++, n++) {
            double a = ours(ctx, texts[i], f), b = native(font, texts[i], 1), off = fabs(a - b), raw = fabs(a - native(font, texts[i], 0));
            if (raw > uncomposed) uncomposed = raw;
            if (off > worst) worst = off;
            if (off > 0.5 || off > b * 0.005) { bad++; printf("FAIL %s \"%s\": core %.3f pt, CoreText %.3f pt\n", faces[f], texts[i], a, b); }
        }
        CFRelease(font); CFRelease(list); CFRelease(url);
    }
    DO(nl_ctx_free(ctx));
    printf("native_width: %d widths, %d outside 0.5 pt and 0.5%%, largest difference %.3f pt (%.3f pt if not composed first)\n", n, bad, worst, uncomposed);
    return bad != 0;
}
