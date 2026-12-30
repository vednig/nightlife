// TEST DOUBLE. Not the product core. See README.md in this directory.
#include "nightlife_fake_header.h"

#include <CoreText/CoreText.h>
#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

struct Ch { std::string s; uint32_t f; };           // one Unicode scalar and its format bits
using Para = std::vector<Ch>;
using Model = std::vector<Para>;

struct Doc {
    Model m{Para{}};
    std::vector<Model> undo, redo;
    std::vector<std::pair<std::string, int>> lost;  // constructs the double drops
    std::vector<std::pair<size_t, std::string>> tables;  // paragraphs before each table, and its label
    bool dirty = false;
    uint64_t txn = 0;
    uint32_t width = 0;
    Model before;
};

struct Ctx {
    std::map<uint64_t, Doc> docs;
    std::map<uint64_t, std::string> bufs;
    std::string error;
};

std::map<uint64_t, Ctx> contexts;
uint64_t next_handle = 1;

Ctx *ctx_of(uint64_t h) { auto it = contexts.find(h); return it == contexts.end() ? nullptr : &it->second; }
int32_t fail(Ctx *c, int32_t code, const char *message) { if (c) c->error = message; return code; }
int32_t give(Ctx *c, std::string s, uint64_t *out) { *out = next_handle++; c->bufs[*out] = std::move(s); return NL_OK; }

// Trap simulation: the Nth call from now traps, and later calls on the same context are counted.
int trap_in = 0, calls_after_trap = 0;
int32_t trap_code = 0;
bool trapped = false;
uint64_t lost_context = 0;
std::set<uint64_t> lost_contexts; // every one so far
int lost_contexts_freed = 0;
bool trap_now(uint64_t h) {
    trap_code = 0;
    if (trapped && h == lost_context) { calls_after_trap++; return true; }
    if (trap_in && --trap_in == 0) { trapped = true; lost_context = h; lost_contexts.insert(h); trap_code = 7; return true; }
    return false;
}

#define CTX(h) if (trap_now(h)) return trap_code ? 0 : NL_E_TRAP; Ctx *c = ctx_of(h); if (!c) return NL_E_INVALID_HANDLE
#define DOC(h) auto di = c->docs.find(h); \
    if (di == c->docs.end()) return fail(c, NL_E_INVALID_HANDLE, "No such document."); Doc &d = di->second

// ---- text

bool split(const std::string &s, uint32_t f, Para &out) {
    for (size_t i = 0; i < s.size();) {
        unsigned char b = s[i];
        size_t n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        for (size_t k = 1; k < n; k++) if ((s[i + k] & 0xC0) != 0x80) return false;
        out.push_back({s.substr(i, n), f});
        i += n;
    }
    return true;
}

// Index of the scalar that starts at `byte`, or -1 if that is not a boundary.
long index_at(const Para &p, uint64_t byte) {
    uint64_t at = 0;
    for (size_t i = 0; i < p.size(); i++) { if (at == byte) return (long)i; at += p[i].s.size(); }
    return at == byte ? (long)p.size() : -1;
}

std::string escape(const std::string &s, bool json) {
    std::string o;
    for (char ch : s) {
        if (json) {
            if (ch == '"' || ch == '\\') { o += '\\'; o += ch; }
            else if ((unsigned char)ch < 32) { char b[8]; snprintf(b, 8, "\\u%04x", ch); o += b; }
            else o += ch;
        } else if (ch == '<') o += "&lt;"; else if (ch == '>') o += "&gt;"; else if (ch == '&') o += "&amp;"; else o += ch;
    }
    return o;
}

std::string unescape(std::string s) {
    const std::pair<const char *, const char *> table[] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}};
    for (auto &[from, to] : table)
        for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += strlen(to)) s.replace(at, strlen(from), to);
    return s;
}

// ---- zip

uint32_t rd(const uint8_t *p, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v |= (uint32_t)p[i] << (8 * i); return v; }
void wr(std::string &o, uint32_t v, int n) { for (int i = 0; i < n; i++) o += (char)(v >> (8 * i)); }

bool unzip(const uint8_t *b, size_t len, const std::string &name, std::string &out) {
    if (len < 22) return false;
    size_t e = len - 22;
    while (rd(b + e, 4) != 0x06054b50) { if (!e) return false; e--; }
    size_t at = rd(b + e + 16, 4);
    for (uint32_t i = rd(b + e + 10, 2); i; i--) {
        if (at + 46 > len || rd(b + at, 4) != 0x02014b50) return false;
        uint32_t method = rd(b + at + 10, 2), packed = rd(b + at + 20, 4), size = rd(b + at + 24, 4);
        uint32_t nl = rd(b + at + 28, 2), local = rd(b + at + 42, 4);
        if (at + 46 + nl > len) return false;
        if (std::string((const char *)b + at + 46, nl) == name) {
            if ((size_t)local + 30 > len) return false;
            size_t data = (size_t)local + 30 + rd(b + local + 26, 2) + rd(b + local + 28, 2);
            if (data + packed > len || size > (64u << 20)) return false;
            if (method == 0) { out.assign((const char *)b + data, packed); return true; }
            out.resize(size);
            z_stream z{};
            z.next_in = (Bytef *)b + data; z.avail_in = packed; z.next_out = (Bytef *)out.data(); z.avail_out = size;
            if (inflateInit2(&z, -15) != Z_OK) return false;
            int r = inflate(&z, Z_FINISH);
            inflateEnd(&z);
            return r == Z_STREAM_END;
        }
        at += 46 + nl + rd(b + at + 30, 2) + rd(b + at + 32, 2);
    }
    return false;
}

std::string zip(const std::vector<std::pair<std::string, std::string>> &files) {
    std::string o, dir;
    for (auto &[name, data] : files) {
        uint32_t crc = (uint32_t)crc32(0, (const Bytef *)data.data(), (uInt)data.size()), at = (uint32_t)o.size();
        auto common = [&](std::string &s) {
            wr(s, 20, 2); wr(s, 0, 2); wr(s, 0, 2); wr(s, 0, 2); wr(s, 0x21, 2); wr(s, crc, 4);
            wr(s, (uint32_t)data.size(), 4); wr(s, (uint32_t)data.size(), 4); wr(s, (uint32_t)name.size(), 2); wr(s, 0, 2);
        };
        wr(o, 0x04034b50, 4); common(o); o += name; o += data;
        wr(dir, 0x02014b50, 4); wr(dir, 20, 2); common(dir); wr(dir, 0, 2); wr(dir, 0, 2); wr(dir, 0, 2); wr(dir, 0, 4); wr(dir, at, 4);
        dir += name;
    }
    uint32_t start = (uint32_t)o.size();
    o += dir;
    wr(o, 0x06054b50, 4); wr(o, 0, 4); wr(o, (uint32_t)files.size(), 2); wr(o, (uint32_t)files.size(), 2);
    wr(o, (uint32_t)dir.size(), 4); wr(o, start, 4); wr(o, 0, 2);
    return o;
}

// ---- minimal document.xml scan

bool parse(const std::string &x, Doc &d) {
    if (x.find("<w:document") == std::string::npos) return false;
    d.m.clear();
    uint32_t f = 0;
    std::map<std::string, int> lost;
    for (size_t i = x.find('<'); i != std::string::npos; i = x.find('<', i)) {
        size_t end = x.find('>', i);
        if (end == std::string::npos) return false;
        std::string tag = x.substr(i + 1, end - i - 1), name = tag.substr(0, tag.find_first_of(" /\t\r\n", tag[0] == '/' ? 1 : 0));
        bool off = tag.find("w:val=\"0\"") != std::string::npos || tag.find("w:val=\"false\"") != std::string::npos || tag.find("w:val=\"none\"") != std::string::npos;
        if (name == "w:tbl") {
            size_t close = x.find("</w:tbl>", end); if (close == std::string::npos) return false;
            auto count = [&](const char *t) { int n = 0; for (size_t k = x.find(t, end); k < close; k = x.find(t, k + 1)) n++; return n; };
            int rows = count("</w:tr>"), cells = count("</w:tc>");
            d.tables.push_back({d.m.size(), "Table (" + std::to_string(rows) + "×" + std::to_string(rows ? cells / rows : 0) + ") — not editable in this version"});
            lost[name]++; end = close;
        } else if (name == "w:p") d.m.emplace_back();
        else if (name == "w:r") f = 0;
        else if (name == "w:b" && !off) f |= 1;
        else if (name == "w:i" && !off) f |= 2;
        else if (name == "w:u" && !off) f |= 4;
        else if (name == "w:t" && tag.back() != '/') {
            size_t close = x.find("</w:t>", end);
            if (close == std::string::npos || d.m.empty()) return false;
            if (!split(unescape(x.substr(end + 1, close - end - 1)), f, d.m.back())) return false;
            end = close;
        } else if (name == "w:drawing" || name == "w:sdt" || name == "w:footnoteReference" || name == "w:hyperlink") lost[name]++;
        i = end;
    }
    if (d.m.empty()) d.m.emplace_back();
    d.lost.assign(lost.begin(), lost.end());
    return true;
}

std::string body(const Model &m) {
    std::string o = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>";
    for (auto &p : m) {
        o += "<w:p>";
        for (size_t i = 0; i < p.size();) {
            size_t j = i; std::string t;
            while (j < p.size() && p[j].f == p[i].f) t += p[j++].s;
            o += "<w:r><w:rPr>"; if (p[i].f & 1) o += "<w:b/>"; if (p[i].f & 2) o += "<w:i/>"; if (p[i].f & 4) o += "<w:u w:val=\"single\"/>";
            o += "</w:rPr><w:t xml:space=\"preserve\">" + escape(t, false) + "</w:t></w:r>";
            i = j;
        }
        o += "</w:p>";
    }
    return o + "</w:body></w:document>";
}

int advance(const Ch &ch) {
    if (ch.s >= "\xCC\x80" && ch.s <= "\xCD\xAF") return 0; // combining marks
    static std::map<std::pair<std::string, uint32_t>, int> cache;
    auto key = std::make_pair(ch.s, ch.f & 3);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    static CTFontRef fonts[4];
    static const CFStringRef names[4] = {CFSTR("Carlito-Regular"), CFSTR("Carlito-Bold"), CFSTR("Carlito-Italic"), CFSTR("Carlito-BoldItalic")};
    CTFontRef &font = fonts[ch.f & 3];
    if (!font) font = CTFontCreateWithName(names[ch.f & 3], 11, nullptr);
    CFStringRef s = CFStringCreateWithBytes(nullptr, (const UInt8 *)ch.s.data(), (CFIndex)ch.s.size(), kCFStringEncodingUTF8, false);
    UniChar u[2]; CGGlyph g[2] = {0, 0}; CFIndex n = CFStringGetLength(s);
    CFStringGetCharacters(s, CFRangeMake(0, n), u); CFRelease(s);
    CGSize size{};
    if (CTFontGetGlyphsForCharacters(font, u, g, n)) CTFontGetAdvancesForGlyphs(font, kCTFontOrientationDefault, g, &size, 1);
    return cache[key] = size.width > 0 ? (int)(size.width * 1000) : 11000;
}

void push(Doc &d) { d.undo.push_back(d.before); if (d.undo.size() > 100) d.undo.erase(d.undo.begin()); d.redo.clear(); d.dirty = true; }

Doc *txn_doc(Ctx *c, uint64_t txn) { for (auto &[h, d] : c->docs) if (txn && d.txn == txn) return &d; return nullptr; }
#define TXN(h) Doc *dp = txn_doc(c, h); if (!dp) return fail(c, NL_E_TXN_STATE, "The transaction is not open."); Doc &d = *dp

}  // namespace

extern "C" {

extern const char nightlife_FAKE_marker[];
__attribute__((used)) const char nightlife_FAKE_marker[] = "NIGHTLIFE_FAKE_CORE";

int32_t blood_thread_enter(void) { return 0; }
void blood_thread_leave(void) {}
int32_t blood_last_trap_code(void) { return trap_code; }
void nightlife_FAKE_trap_in(int calls) { trap_in = calls; trapped = false; trap_code = 0; calls_after_trap = 0; }
int nightlife_FAKE_calls_after_trap(void) { return trapped ? calls_after_trap : -1; }
int nightlife_FAKE_lost_contexts_freed(void) { return lost_contexts_freed; }
int nightlife_FAKE_deletes = 0;
int nightlife_FAKE_width_changes = 0; // layouts at another width than the one before
int nightlife_FAKE_refused_commits = 0; // the next commits are refused: undone and closed
int nightlife_FAKE_aborts = 0;
int nightlife_FAKE_failing_saves = 0; // the next saves fail without a trap
const char *blood_last_trap_msg(void) { return trap_code ? "simulated trap" : ""; }

uint32_t nl_abi_version(void) { return NL_ABI_MAJOR << 16 | NL_ABI_MINOR; }
int32_t nl_ctx_new(uint32_t major, uint32_t minor, uint64_t *out) {
    trap_code = 0;
    if (major != 1 || minor > 3) return NL_E_VERSION;
    *out = next_handle++; contexts[*out]; return NL_OK;
}
int32_t nl_ctx_free(uint64_t h) { trap_code = 0; lost_contexts_freed += (int)lost_contexts.erase(h); return contexts.erase(h) ? NL_OK : NL_E_INVALID_HANDLE; }
int32_t nl_ctx_last_error(uint64_t h, uint64_t *out) { CTX(h); return give(c, c->error, out); }

int32_t nl_buf_len(uint64_t h, uint64_t b, uint64_t *out) {
    CTX(h); auto it = c->bufs.find(b); if (it == c->bufs.end()) return fail(c, NL_E_INVALID_HANDLE, "No such buffer.");
    *out = it->second.size(); return NL_OK;
}
int32_t nl_buf_copy(uint64_t h, uint64_t b, uint8_t *dst, size_t n) {
    CTX(h); auto it = c->bufs.find(b); if (it == c->bufs.end()) return fail(c, NL_E_INVALID_HANDLE, "No such buffer.");
    if (n < it->second.size()) return fail(c, NL_E_RANGE, "The destination is too small.");
    memcpy(dst, it->second.data(), it->second.size()); return NL_OK;
}
int32_t nl_buf_free(uint64_t h, uint64_t b) { CTX(h); return c->bufs.erase(b) ? NL_OK : fail(c, NL_E_INVALID_HANDLE, "No such buffer."); }

int32_t nl_doc_new(uint64_t h, uint64_t *out) { CTX(h); *out = next_handle++; c->docs[*out]; return NL_OK; }
int32_t nl_doc_open_docx(uint64_t h, const uint8_t *b, size_t n, uint64_t *out) {
    CTX(h);
    if (n >= 4 && rd(b, 4) == 0xE011CFD0) return fail(c, NL_E_UNSUPPORTED, "This document is password-protected (encrypted).");
    std::string x; Doc d;
    if (!unzip(b, n, "word/document.xml", x) || !parse(x, d)) return fail(c, NL_E_FORMAT, "This file is damaged, so it cannot be opened.");
    *out = next_handle++; c->docs[*out] = std::move(d); return NL_OK;
}
int32_t nl_doc_save_docx(uint64_t h, uint64_t doc, uint64_t *out) {
    CTX(h); DOC(doc);
    if (nightlife_FAKE_failing_saves > 0) { nightlife_FAKE_failing_saves--; *out = 0; return fail(c, NL_E_INTERNAL, "The document could not be saved. Nothing was written."); }
    return give(c, zip({
        {"[Content_Types].xml", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/></Types>"},
        {"_rels/.rels", "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>"},
        {"word/document.xml", body(d.m)}}), out);
}
int32_t nl_doc_mark_saved(uint64_t h, uint64_t doc) { CTX(h); DOC(doc); d.dirty = false; return NL_OK; }

// Boundaries come from Core Foundation, not from the UAX #29 tables the real core uses.
static int32_t boundary(Ctx *c, Doc &d, uint64_t p, uint64_t at, uint32_t kind, uint32_t dir, uint64_t *out) {
    *out = 0; if (p >= d.m.size()) return fail(c, NL_E_RANGE, "No such paragraph.");
    long i = index_at(d.m[p], at); if (i < 0) return fail(c, NL_E_RANGE, "The offset is not a character boundary.");
    if ((kind != NL_BOUNDARY_GRAPHEME && kind != NL_BOUNDARY_WORD) || dir > NL_DIR_NEXT) return fail(c, NL_E_INVALID_ARG, "No such boundary.");
    *out = at; if (dir == NL_DIR_NEXT ? i == (long)d.m[p].size() : i == 0) return NL_OK;
    std::string s; for (auto &ch : d.m[p]) s += ch.s;
    auto utf16 = [](unsigned char b) { return (b & 0xC0) == 0x80 ? 0 : b >= 0xF0 ? 2 : 1; };
    CFIndex u = 0; for (uint64_t k = 0; k < at; k++) u += utf16((unsigned char)s[k]);
    CFStringRef cf = CFStringCreateWithBytes(nullptr, (const UInt8 *)s.data(), (CFIndex)s.size(), kCFStringEncodingUTF8, false);
    CFIndex probe = dir == NL_DIR_NEXT ? u : u - 1; CFRange r;
    if (kind == NL_BOUNDARY_GRAPHEME) r = CFStringGetRangeOfComposedCharactersAtIndex(cf, probe);
    else {
        CFStringTokenizerRef t = CFStringTokenizerCreate(nullptr, cf, CFRangeMake(0, CFStringGetLength(cf)), kCFStringTokenizerUnitWordBoundary, nullptr);
        CFStringTokenizerGoToTokenAtIndex(t, probe); r = CFStringTokenizerGetCurrentTokenRange(t); CFRelease(t);
        if (r.location == kCFNotFound) r = CFRangeMake(probe, 1);
    }
    CFRelease(cf);
    CFIndex target = dir == NL_DIR_NEXT ? r.location + r.length : r.location; uint64_t k = 0;
    for (CFIndex n = 0; k < s.size(); k++) { if (n >= target && (s[k] & 0xC0) != 0x80) break; n += utf16((unsigned char)s[k]); }
    *out = k; return NL_OK;
}
int32_t nl_doc_boundary(uint64_t h, uint64_t doc, uint64_t p, uint64_t at, uint32_t kind, uint32_t dir, uint64_t *out) {
    CTX(h); DOC(doc);
    if (kind != NL_BOUNDARY_WORD_START && kind != NL_BOUNDARY_WORD_END) return boundary(c, d, p, at, kind, dir, out);
    if (int32_t bad = boundary(c, d, p, at, NL_BOUNDARY_WORD, dir, out)) return bad;
    uint64_t length = 0, best = 0; for (auto &ch : d.m[p]) length += ch.s.size();
    best = dir == NL_DIR_NEXT ? length : 0;
    for (uint64_t a = 0, b = 0; a < length; a = b) {
        boundary(c, d, p, a, NL_BOUNDARY_WORD, NL_DIR_NEXT, &b);
        bool word = false;
        for (long i = index_at(d.m[p], a), j = index_at(d.m[p], b); i < j; i++) {
            CFStringRef s = CFStringCreateWithBytes(nullptr, (const UInt8 *)d.m[p][i].s.data(), (CFIndex)d.m[p][i].s.size(), kCFStringEncodingUTF8, false);
            word |= (bool)CFStringFindCharacterFromSet(s, CFCharacterSetGetPredefined(kCFCharacterSetAlphaNumeric), CFRangeMake(0, CFStringGetLength(s)), 0, nullptr);
            CFRelease(s);
        }
        uint64_t edge = kind == NL_BOUNDARY_WORD_START ? a : b;
        if (!word) continue;
        if (dir == NL_DIR_PREV && edge < at) best = edge;
        if (dir == NL_DIR_NEXT && edge > at) { best = edge; break; }
    }
    *out = best; return NL_OK;
}
int32_t nl_doc_close(uint64_t h, uint64_t doc) { CTX(h); return c->docs.erase(doc) ? NL_OK : fail(c, NL_E_INVALID_HANDLE, "No such document."); }

int32_t nl_doc_paragraph_count(uint64_t h, uint64_t doc, uint64_t *out) { CTX(h); DOC(doc); *out = d.m.size(); return NL_OK; }
int32_t nl_doc_paragraph_text(uint64_t h, uint64_t doc, uint64_t p, uint64_t *out) {
    CTX(h); DOC(doc); if (p >= d.m.size()) return fail(c, NL_E_RANGE, "No such paragraph.");
    std::string s; for (auto &ch : d.m[p]) s += ch.s; return give(c, s, out);
}
int32_t nl_doc_fidelity_report(uint64_t h, uint64_t doc, uint64_t *out) {
    CTX(h); DOC(doc);
    std::string o = "{\"format\":\"docx\",\"level\":\"F1\",\"preserved_parts\":[],\"unsupported\":[";
    for (size_t i = 0; i < d.lost.size(); i++)
        o += (i ? "," : "") + ("{\"construct\":\"" + d.lost[i].first) + "\",\"count\":" + std::to_string(d.lost[i].second) + ",\"handling\":\"dropped-on-edit\",\"location\":\"word/document.xml\"}";
    return give(c, o + "],\"content_loss\":" + (d.lost.empty() ? "false" : "true") + "}", out);
}
int32_t nl_doc_is_dirty(uint64_t h, uint64_t doc, uint32_t *out) { CTX(h); DOC(doc); *out = d.dirty; return NL_OK; }

int32_t nl_txn_begin(uint64_t h, uint64_t doc, uint64_t *out) {
    CTX(h); DOC(doc); if (d.txn) return fail(c, NL_E_TXN_STATE, "A transaction is already open.");
    d.before = d.m; *out = d.txn = next_handle++; return NL_OK;
}
int32_t nl_txn_insert_text(uint64_t h, uint64_t t, uint64_t p, uint64_t at, const uint8_t *s, size_t n) {
    CTX(h); TXN(t); if (p >= d.m.size()) return fail(c, NL_E_RANGE, "No such paragraph.");
    long i = index_at(d.m[p], at); if (i < 0) return fail(c, NL_E_RANGE, "The offset is not a character boundary.");
    uint32_t f = d.m[p].empty() ? 0 : d.m[p][i ? i - 1 : 0].f;
    Para text; if (!split(std::string((const char *)s, n), f, text)) return fail(c, NL_E_UTF8, "The text is not valid UTF-8.");
    Para tail(d.m[p].begin() + i, d.m[p].end()); d.m[p].resize(i);
    for (auto &ch : text) { if (ch.s == "\n") d.m.insert(d.m.begin() + ++p, Para{}); else d.m[p].push_back(ch); }
    d.m[p].insert(d.m[p].end(), tail.begin(), tail.end()); return NL_OK;
}
int32_t nl_txn_delete_text(uint64_t h, uint64_t t, uint64_t p, uint64_t at, uint64_t n) {
    nightlife_FAKE_deletes++;
    CTX(h); TXN(t); if (p >= d.m.size()) return fail(c, NL_E_RANGE, "No such paragraph.");
    long i = index_at(d.m[p], at); if (i < 0) return fail(c, NL_E_RANGE, "The offset is not a character boundary.");
    while (n) {
        if ((size_t)i < d.m[p].size()) {
            size_t k = d.m[p][i].s.size(); if (k > n) return fail(c, NL_E_RANGE, "The length is not a character boundary.");
            n -= k; d.m[p].erase(d.m[p].begin() + i);
        } else {
            if (p + 1 >= d.m.size()) return fail(c, NL_E_RANGE, "The range passes the end of the document.");
            Para q = d.m[p + 1]; d.m.erase(d.m.begin() + p + 1); d.m[p].insert(d.m[p].end(), q.begin(), q.end()); n--;
        }
    }
    return NL_OK;
}
int32_t nl_txn_set_format(uint64_t h, uint64_t t, uint64_t p, uint64_t at, uint64_t n, uint32_t mask, uint32_t values) {
    CTX(h); TXN(t); if (p >= d.m.size()) return fail(c, NL_E_RANGE, "No such paragraph.");
    long i = index_at(d.m[p], at), j = index_at(d.m[p], at + n); if (i < 0 || j < 0) return fail(c, NL_E_RANGE, "The range is not on character boundaries.");
    for (; i < j; i++) d.m[p][i].f = (d.m[p][i].f & ~mask) | (values & mask);
    return NL_OK;
}
int32_t nl_txn_commit(uint64_t h, uint64_t t) {
    CTX(h); TXN(t); d.txn = 0;
    if (nightlife_FAKE_refused_commits > 0) {
        nightlife_FAKE_refused_commits--; d.m = d.before;
        return fail(c, NL_E_UNSUPPORTED, "This change can't be saved correctly, so it was not made. Nothing was changed.");
    }
    push(d); return NL_OK;
}
int32_t nl_txn_abort(uint64_t h, uint64_t t) { nightlife_FAKE_aborts++; CTX(h); TXN(t); d.txn = 0; d.m = d.before; return NL_OK; }

int32_t nl_doc_undo(uint64_t h, uint64_t doc, uint32_t *did) {
    CTX(h); DOC(doc); *did = !d.undo.empty(); if (!*did) return NL_OK;
    d.redo.push_back(d.m); d.m = d.undo.back(); d.undo.pop_back(); d.dirty = true; return NL_OK;
}
int32_t nl_doc_redo(uint64_t h, uint64_t doc, uint32_t *did) {
    CTX(h); DOC(doc); *did = !d.redo.empty(); if (!*did) return NL_OK;
    d.undo.push_back(d.m); d.m = d.redo.back(); d.redo.pop_back(); d.dirty = true; return NL_OK;
}

// The whole layout is computed either way, so the double's timings say nothing about the real core.
static int32_t layout(uint64_t h, uint64_t doc, uint32_t width, bool ranged, uint64_t from, uint64_t to, uint64_t *out) {
    CTX(h); DOC(doc); if (width != d.width) { d.width = width; nightlife_FAKE_width_changes++; } if (width == 0) width = 612000;
    if (from > to) { *out = 0; return fail(c, NL_E_INVALID_ARG, "y_from is past y_to."); }
    auto wanted = [&](int y, int h) { return !ranged || ((uint64_t)(y + h) > from && (uint64_t)y < to); };
    uint64_t rev = width;
    const int edge = 72000, margin = std::min(edge, (int)width / 8), right = (int)width - margin;
    const int page = 792000; int pages = 1;
    std::string o = "{\"v\":1,\"page\":{\"w\":" + std::to_string(width) + ",\"h\":792000,\"margin\":" + std::to_string(margin)
        + ",\"margins\":{\"top\":72000,\"right\":" + std::to_string(margin) + ",\"bottom\":72000,\"left\":" + std::to_string(margin) + "}},\"lines\":[";
    int y = edge; bool first = true; std::string blocks;
    auto place = [&](size_t before) {
        for (auto &[at, label] : d.tables) if (std::min(at, d.m.size()) == before) {
            if (y + 24000 > pages * page - edge) y = pages++ * page + edge;
            rev = rev * 1099511628211u + (uint64_t)y;
            if (wanted(y, 24000)) blocks += (blocks.empty() ? "" : ",") + ("{\"kind\":\"table\",\"para_after\":" + std::to_string(before)) + ",\"y\":" + std::to_string(y) + ",\"h\":24000,\"label\":\"" + label + "\"}";
            y += 30000;
        }
    };
    for (size_t p = 0; p < d.m.size(); p++) {
        place(p);
        const Para &t = d.m[p]; size_t i = 0; uint64_t byte = 0;
        do {
            int x = margin; size_t j = i, brk = 0;
            while (j < t.size()) { int a = advance(t[j]); if (x + a > right && j > i && t[j].s != " ") break; x += a; j++; if (t[j - 1].s == " ") brk = j; if (t[j - 1].s == "\v") { brk = j; break; } }
            if (j < t.size() && brk > i) j = brk;
            if (y + 14000 > pages * page - edge) y = pages++ * page + edge;
            rev = rev * 1099511628211u + (uint64_t)y;
            if (!wanted(y, 14000)) { for (size_t a = i; a < j; a++) byte += t[a].s.size(); y += 14000; i = j; continue; }
            o += std::string(first ? "" : ",") + "{\"para\":" + std::to_string(p) + ",\"y\":" + std::to_string(y) + ",\"baseline\":" + std::to_string(y + 10500) + ",\"h\":14000,\"runs\":[";
            first = false; x = margin;
            for (size_t a = i; a < j;) {
                size_t b = a; int w = 0; std::string s, adv;
                while (b < j && t[b].f == t[a].f) { int v = advance(t[b]); w += v; s += t[b].s; adv += (adv.empty() ? "" : ",") + std::to_string(v); b++; }
                uint32_t f = t[a].f;
                o += std::string(a > i ? "," : "") + "{\"x\":" + std::to_string(x) + ",\"w\":" + std::to_string(w) + ",\"text\":\"" + escape(s, true) + "\",\"byte_start\":" + std::to_string(byte)
                    + ",\"font\":\"Carlito\",\"size\":11000,\"b\":" + std::to_string(f & 1) + ",\"i\":" + std::to_string(f >> 1 & 1) + ",\"u\":" + std::to_string(f >> 2 & 1) + ",\"advances\":[" + adv + "]}";
                x += w; byte += s.size(); a = b;
            }
            o += "]}"; y += 14000; i = j;
        } while (i < t.size());
        y += 6000;
    }
    place(d.m.size());
    return give(c, o + "],\"blocks\":[" + blocks + "],\"pages\":" + std::to_string(pages) + (ranged ? ",\"total_h\":" + std::to_string(pages * page) + ",\"rev\":" + std::to_string(rev) : "") + "}", out);
}
int32_t nl_doc_layout(uint64_t h, uint64_t doc, uint32_t width, uint64_t *out) { return layout(h, doc, width, false, 0, 0, out); }
int32_t nl_doc_layout_range(uint64_t h, uint64_t doc, uint32_t width, uint64_t from, uint64_t to, uint64_t *out) {
    return layout(h, doc, width, true, from, to, out);
}

int32_t nl_command_list(uint64_t h, uint64_t *out) {
    CTX(h);
    return give(c, R"({"v":1,"commands":[{"id":"file.new","label":"New","shortcut":{"apple":"Cmd+N"}},
{"id":"file.open","label":"Open","shortcut":{"apple":"Cmd+O"}},
{"id":"file.save","label":"Save","shortcut":{"apple":"Cmd+S"}},
{"id":"file.save_as","label":"Save As","shortcut":{"apple":"Shift+Cmd+S"}},
{"id":"file.close","label":"Close","shortcut":{"apple":"Cmd+W"}},
{"id":"edit.undo","label":"Undo","shortcut":{"apple":"Cmd+Z"}},
{"id":"edit.redo","label":"Redo","shortcut":{"apple":"Shift+Cmd+Z"}},
{"id":"format.bold","label":"Bold","shortcut":{"apple":"Cmd+B"}},
{"id":"format.italic","label":"Italic","shortcut":{"apple":"Cmd+I"}},
{"id":"format.underline","label":"Underline","shortcut":{"apple":"Cmd+U"}}]})", out);
}

}  // extern "C"
