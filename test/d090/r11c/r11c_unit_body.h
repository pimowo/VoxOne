// VOX-D090-08 / R11C — direct, bounded-buffer tests of the production conversion.
//
// Appended by test/d090/r11c/r11c_verify.py after three verbatim extracts:
//   r11b::Audio::unicode2utf8            R11B production body (saved input copy) — ORACLE
//   r11c::unicode2utf8_bounded           R11C production body (repository)        — UNDER TEST
//   r11c::Audio::unicode2utf8            R11C production legacy entry (repository) — UNDER TEST
// Inside the two R11C extracts only, malloc/free are mapped to counting wrappers
// (u::test_malloc / u::test_free) with optional failure injection; R11B uses libc.
//
// Safety is NOT inferred only from the absence of sanitizer reports. Every call is
// made on one of four placements of a buffer of exactly `cap` bytes:
//   P0 heap block of exactly cap bytes        (ASan redzone right after the last byte)
//   P1 end of the buffer at a PROT_NONE page  (any access at index >= cap -> SIGSEGV)
//   P2 start of the buffer at a page boundary after a PROT_NONE page (index < 0 -> SIGSEGV)
//   P3 heap block with 64-byte canaries before and after (checked byte by byte)
// and the complete buffer content is compared after the call: result bytes, the
// NUL position and every byte after the NUL up to cap (must be unchanged).
// The expected result is derived from an independent model of the R11B algorithm,
// itself checked against the R11B oracle on a buffer large enough to never overflow.

#include <random>
#include <sys/mman.h>
#include <unistd.h>

namespace u {
using Bytes = std::vector<uint8_t>;

struct Seq { uint8_t b[3]; uint8_t n; };

// Independent model of the R11B conversion (no bound). in[0..len] (len + 1 bytes) readable.
std::vector<Seq> model(const uint8_t* in, uint32_t len) {
    bool bitorder = false;
    uint32_t j = 0;
    for(uint32_t m = 0; m + 1 < len; ++m) {
        if(in[m] == 0xFE && in[m + 1] == 0xFF) { bitorder = true; j = m + 2; }
        if(in[m] == 0xFF && in[m + 1] == 0xFE) { bitorder = false; j = m + 2; }
    }
    std::vector<Seq> out;
    if(j > 0) {
        for(uint32_t k = j; k < len; k += 2) {
            uint8_t h, l;
            if(bitorder) { h = in[k]; l = in[k + 1]; } else { l = in[k]; h = in[k + 1]; }
            const uint16_t v = static_cast<uint16_t>((h << 8) | l);
            Seq s{};
            if(v < 0x80) { s.b[0] = l; s.n = 1; }
            else if(v < 0x800) { s.b[0] = static_cast<uint8_t>((v >> 6) | 0xC0); s.b[1] = static_cast<uint8_t>((v & 0x3F) | 0x80); s.n = 2; }
            else { s.b[0] = static_cast<uint8_t>((v >> 12) | 0xE0); s.b[1] = static_cast<uint8_t>(((v >> 6) & 0x3F) | 0x80);
                   s.b[2] = static_cast<uint8_t>((v & 0x3F) | 0x80); s.n = 3; }
            out.push_back(s);
        }
    }
    return out;
}

Bytes concat(const std::vector<Seq>& s, size_t budget, size_t* chars, bool* truncated) {
    Bytes o;
    size_t c = 0;
    for(const Seq& q : s) {
        if(o.size() + q.n > budget) { *truncated = true; *chars = c; return o; }
        o.insert(o.end(), q.b, q.b + q.n);
        ++c;
    }
    *truncated = false;
    *chars = c;
    return o;
}

enum class U8 { Valid, ValidSurrogate, Invalid };
// RFC 3629 check; surrogate code points (CESU-style 3-byte encodings) reported separately.
U8 utf8(const uint8_t* p, size_t n) {
    bool sur = false;
    for(size_t i = 0; i < n;) {
        const uint8_t c = p[i];
        if(c < 0x80) { ++i; continue; }
        size_t need; uint32_t cp;
        if(c >= 0xC2 && c <= 0xDF) { need = 1; cp = c & 0x1F; }
        else if(c >= 0xE0 && c <= 0xEF) { need = 2; cp = c & 0x0F; }
        else if(c >= 0xF0 && c <= 0xF4) { need = 3; cp = c & 0x07; }
        else return U8::Invalid;
        if(i + need >= n) return U8::Invalid;   // truncated sequence: continuation bytes i+1..i+need must exist
        for(size_t t = 1; t <= need; ++t) {
            if((p[i + t] & 0xC0) != 0x80) return U8::Invalid;
            cp = (cp << 6) | (p[i + t] & 0x3F);
        }
        if((need == 2 && cp < 0x800) || (need == 3 && (cp < 0x10000 || cp > 0x10FFFF))) return U8::Invalid;
        if(cp >= 0xD800 && cp <= 0xDFFF) sur = true;
        i += need + 1;
    }
    return sur ? U8::ValidSurrogate : U8::Valid;
}

// ---- allocation accounting for the R11C extracts
long g_alloc = 0, g_free = 0, g_failNext = 0, g_logE = 0;
void* test_malloc(size_t n) {
    if(g_failNext) { g_failNext = 0; return nullptr; }
    ++g_alloc;
    return ::malloc(n);
}
void test_free(void* p) { if(p) ++g_free; ::free(p); }

// ---- guarded placements
size_t g_page = 0;
uint8_t* g_region = nullptr;   // [guard][data][guard]
void init_pages() {
    g_page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    void* r = mmap(nullptr, 3 * g_page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if(r == MAP_FAILED) { std::perror("mmap"); std::exit(2); }
    g_region = static_cast<uint8_t*>(r);
    if(mprotect(g_region, g_page, PROT_NONE) || mprotect(g_region + 2 * g_page, g_page, PROT_NONE)) { std::perror("mprotect"); std::exit(2); }
}

struct Stats {
    long calls = 0, fit = 0, truncated = 0, contract = 0, cap0 = 0, oracle_checked = 0, oracle_identical = 0,
         model_vs_oracle = 0, utf8_valid = 0, utf8_surrogate = 0, utf8_invalid = 0, failures = 0, legacy = 0,
         oom = 0, max_len = 0, max_cap = 0, nonempty_truncated = 0;
    long placement[4] = {0, 0, 0, 0};
};
Stats S;
std::vector<std::string> g_fail;

void fail(const std::string& why) {
    ++S.failures;
    if(g_fail.size() < 40) g_fail.push_back(why);
}

// memcmp/memcpy with n == 0 may receive vector::data() == nullptr (UB): guard explicitly.
bool same(const uint8_t* a, const uint8_t* b, size_t n) { return n == 0 || std::memcmp(a, b, n) == 0; }

std::string hexs(const uint8_t* p, size_t n) {
    std::string s; char b[3];
    for(size_t i = 0; i < n; ++i) { std::snprintf(b, sizeof b, "%02x", p[i]); s += b; }
    return s;
}

// One checked call. `content` has at least cap bytes describing the buffer before the call
// (input, terminator at [len] when len < cap, filler after). legacy: call r11c::Audio::unicode2utf8.
void check_call(const Bytes& content, uint32_t len, size_t cap, int placement, bool legacy, const char* tag) {
    ++S.calls; ++S.placement[placement];
    if(len > S.max_len) S.max_len = len;
    if(static_cast<long>(cap) > S.max_cap) S.max_cap = static_cast<long>(cap);
    uint8_t* raw = nullptr;
    uint8_t* buf = nullptr;
    const bool pageable = cap <= g_page;
    if((placement == 1 || placement == 2) && !pageable) placement = 3;
    switch(placement) {
        case 0: raw = static_cast<uint8_t*>(::malloc(cap ? cap : 1)); buf = raw; break;
        case 1: buf = g_region + 2 * g_page - cap; break;
        case 2: buf = g_region + g_page; break;
        default: raw = static_cast<uint8_t*>(::malloc(cap + 128)); std::memset(raw, 0xA5, cap + 128); buf = raw + 64; break;
    }
    if(cap) std::memcpy(buf, content.data(), cap);
    const long a0 = g_alloc, f0 = g_free;
    if(legacy) { r11c::Audio a; a.unicode2utf8(reinterpret_cast<char*>(buf), len); }
    else r11c::unicode2utf8_bounded(reinterpret_cast<char*>(buf), len, cap);
    const long da = g_alloc - a0, df = g_free - f0;

    char where[160];
    std::snprintf(where, sizeof where, "%s len=%u cap=%zu placement=P%d legacy=%d", tag, len, cap, placement, legacy ? 1 : 0);
    if(placement == 3) {
        for(size_t i = 0; i < 64; ++i)
            if(raw[i] != 0xA5 || raw[64 + cap + i] != 0xA5) { fail(std::string(where) + " canary modified"); break; }
    }
    if(cap == 0) {
        ++S.cap0;
        if(da || df) fail(std::string(where) + " cap=0 allocated");
    }
    else if(len >= cap) {
        ++S.contract;
        if(buf[0] != 0) fail(std::string(where) + " contract violation: buff[0] != 0");
        if(std::memcmp(buf + 1, content.data() + 1, cap - 1)) fail(std::string(where) + " contract violation: buffer modified beyond [0]");
        if(da || df) fail(std::string(where) + " contract violation: allocated");
    }
    else {
        const std::vector<Seq> seq = model(content.data(), len);
        size_t chars = 0; bool trunc = false;
        const Bytes exp = concat(seq, cap - 1, &chars, &trunc);
        const size_t M = exp.size();
        if(da != 1 || df != 1) fail(std::string(where) + " allocation balance alloc=" + std::to_string(da) + " free=" + std::to_string(df));
        if(!same(buf, exp.data(), M) || buf[M] != 0)
            fail(std::string(where) + " result differs: got " + hexs(buf, M + 1 < cap ? M + 1 : cap) + " exp " + hexs(exp.data(), M) + "00");
        if(M + 1 < cap && std::memcmp(buf + M + 1, content.data() + M + 1, cap - M - 1))
            fail(std::string(where) + " bytes after the NUL modified");
        if(M > cap - 1) fail(std::string(where) + " length > cap - 1");
        switch(utf8(buf, M)) {
            case U8::Valid: ++S.utf8_valid; break;
            case U8::ValidSurrogate: ++S.utf8_surrogate; break;
            default: ++S.utf8_invalid; fail(std::string(where) + " invalid UTF-8 " + hexs(buf, M)); break;
        }
        if(trunc) { ++S.truncated; if(M) ++S.nonempty_truncated; } else ++S.fit;
        // R11B oracle on a buffer that can hold any R11B result (len + 1 + 3 * len / 2 + slack).
        if(len >= 2) {
            const size_t big = cap + 3 * static_cast<size_t>(len) + 16;
            Bytes ob(big, 0x5A);
            std::memcpy(ob.data(), content.data(), cap);
            r11b::Audio o; o.unicode2utf8(reinterpret_cast<char*>(ob.data()), len);
            size_t allc = 0; bool t2 = false;
            const Bytes full = concat(seq, SIZE_MAX, &allc, &t2);
            ++S.oracle_checked;
            if(!same(ob.data(), full.data(), full.size()) || ob[full.size()] != 0)
                fail(std::string(where) + " model differs from the R11B oracle");
            else ++S.model_vs_oracle;
            if(!trunc) {   // fits: R11C must be byte-identical to R11B including the NUL
                if(std::memcmp(ob.data(), buf, M + 1)) fail(std::string(where) + " fitting result not identical to R11B");
                else ++S.oracle_identical;
            }
        }
    }
    if(legacy) ++S.legacy;
    if(raw) ::free(raw);
}

// ---- input generation
std::mt19937_64 R;
uint32_t rnd(uint32_t n) { return n ? static_cast<uint32_t>(R() % n) : 0; }

void put_unit(Bytes& b, uint16_t v, bool be) {
    if(be) { b.push_back(static_cast<uint8_t>(v >> 8)); b.push_back(static_cast<uint8_t>(v)); }
    else { b.push_back(static_cast<uint8_t>(v)); b.push_back(static_cast<uint8_t>(v >> 8)); }
}

uint16_t rnd_unit() {
    switch(rnd(10)) {
        case 0: case 1: return static_cast<uint16_t>(0x20 + rnd(0x5F));
        case 2: case 3: return static_cast<uint16_t>(0x80 + rnd(0x780));
        case 4: case 5: return static_cast<uint16_t>(0x800 + rnd(0xF800));
        case 6: return 0x4E2D;
        case 7: return static_cast<uint16_t>(0xD800 + rnd(0x800));          // surrogate halves
        case 8: { static const uint16_t sp[] = {0xFEFF, 0xFFFE, 0x00FF, 0xFF00, 0x00FE, 0xFE00, 0x0000, 0x007F, 0x0080, 0x07FF, 0x0800, 0xFFFF};
                  return sp[rnd(12)]; }
        default: return static_cast<uint16_t>(R());
    }
}

// Buffer content for (len, cap): payload of len bytes, terminator at [len], filler afterwards.
Bytes make_content(uint32_t len, size_t cap, int style) {
    Bytes p;
    const bool be = rnd(2);
    switch(style) {
        case 0:  // parser-like: encoding byte 01, BOM, units
            p.push_back(1); if(be) { p.push_back(0xFE); p.push_back(0xFF); } else { p.push_back(0xFF); p.push_back(0xFE); }
            break;
        case 1:  // BOM at offset 0
            if(be) { p.push_back(0xFE); p.push_back(0xFF); } else { p.push_back(0xFF); p.push_back(0xFE); }
            break;
        case 2:  // no BOM at the start (may appear by chance later)
            break;
        default: // random prefix then BOM
            for(uint32_t i = rnd(5); i; --i) p.push_back(static_cast<uint8_t>(R()));
            if(be) { p.push_back(0xFE); p.push_back(0xFF); } else { p.push_back(0xFF); p.push_back(0xFE); }
            break;
    }
    while(p.size() < len) {
        if(rnd(40) == 0) { if(rnd(2)) { p.push_back(0xFF); p.push_back(0xFE); } else { p.push_back(0xFE); p.push_back(0xFF); } }
        else if(rnd(60) == 0) p.push_back(static_cast<uint8_t>(R()));
        else put_unit(p, rnd_unit(), be);
    }
    p.resize(len);
    Bytes c(cap > len + 1 ? cap : len + 1);
    if(len) std::memcpy(c.data(), p.data(), len);
    c[len] = rnd(2) ? 0 : static_cast<uint8_t>(R());
    for(size_t i = len + 1; i < c.size(); ++i) c[i] = static_cast<uint8_t>(R());
    if(c.size() < cap) c.resize(cap);
    return c;
}

Bytes pattern_content(const std::vector<uint16_t>& units, bool be, bool parser_prefix, size_t cap, uint32_t* len_out) {
    Bytes p;
    if(parser_prefix) p.push_back(1);
    if(be) { p.push_back(0xFE); p.push_back(0xFF); } else { p.push_back(0xFF); p.push_back(0xFE); }
    for(uint16_t v : units) put_unit(p, v, be);
    *len_out = static_cast<uint32_t>(p.size());
    Bytes c(cap > p.size() + 1 ? cap : p.size() + 1, 0x00);
    std::memcpy(c.data(), p.data(), p.size());
    c[p.size()] = 0;
    for(size_t i = p.size() + 1; i < c.size(); ++i) c[i] = static_cast<uint8_t>(0xC3 ^ i);
    return c;
}
}  // namespace u

int main(int argc, char** argv) {
    using namespace u;
    const uint64_t seed = argc > 1 ? std::strtoull(argv[1], nullptr, 0) : 1;
    const long iterations = argc > 2 ? std::strtol(argv[2], nullptr, 0) : 100000;
    R.seed(seed);
    init_pages();

    // 1. Deterministic boundary sweep: pattern x unit count x cap, all four placements rotating.
    const std::vector<std::vector<uint16_t>> patterns = {
        {0x0041}, {0x00E9}, {0x4E2D}, {0xD83D, 0xDE00}, {0x00E9, 0x4E2D}, {0x0041, 0x4E2D, 0x4E2D}, {0x4E2D, 0x00E9, 0x0041}};
    long sweep = 0;
    for(size_t pi = 0; pi < patterns.size(); ++pi)
        for(int be = 0; be < 2; ++be)
            for(int prefix = 0; prefix < 2; ++prefix)
                for(size_t n = 0; n <= 130; n += (n < 90 ? 1 : 2)) {
                    std::vector<uint16_t> units;
                    for(size_t i = 0; i < n; ++i) units.push_back(patterns[pi][i % patterns[pi].size()]);
                    uint32_t len = 0;
                    pattern_content(units, be, prefix, 1, &len);
                    for(size_t cap = 1; cap <= len + 3 * n + 4 && cap <= 400; ++cap) {
                        uint32_t l2 = 0;
                        const Bytes c = pattern_content(units, be, prefix, cap, &l2);
                        check_call(c, l2, cap, static_cast<int>(sweep % 4), false, "sweep");
                        ++sweep;
                    }
                }
    // 2. Parser contract (cap 256, fs <= 255) for every unit count and every pattern, all placements.
    long parser = 0;
    for(size_t pi = 0; pi < patterns.size(); ++pi)
        for(int be = 0; be < 2; ++be)
            for(size_t n = 0; n <= 300; ++n) {
                std::vector<uint16_t> units;
                for(size_t i = 0; i < n; ++i) units.push_back(patterns[pi][i % patterns[pi].size()]);
                uint32_t len = 0;
                Bytes c = pattern_content(units, be, true, 256, &len);
                if(len > 255) { len = 255; c[255] = 0; }   // parser copies fs = min(framesize, 255), value[fs] = 0
                for(int pl = 0; pl < 4; ++pl) { check_call(c, len, 256, pl, false, "parser256"); ++parser; }
            }
    // 3. Random property test.
    for(long it = 0; it < iterations; ++it) {
        uint32_t len;
        switch(rnd(10)) {
            case 0: case 1: case 2: case 3: len = rnd(301); break;
            case 4: case 5: case 6: len = 160 + rnd(100); break;
            case 7: case 8: len = rnd(21); break;
            default: len = 300 + rnd(400); break;
        }
        size_t cap;
        const uint32_t k = rnd(100);
        if(k < 2 && len > 0) cap = 1 + rnd(len);                  // contract violation (len >= cap)
        else if(k < 50) cap = len < 256 ? 256 : static_cast<size_t>(len) + 1;
        else if(k < 75) cap = static_cast<size_t>(len) + 1;
        else cap = static_cast<size_t>(len) + 1 + rnd(400);
        const Bytes c = make_content(len, cap, static_cast<int>(rnd(4)));
        check_call(c, len, cap, static_cast<int>(rnd(4)), false, "random");
        if(rnd(8) == 0 && len < 4096) {                               // legacy entry: cap = len + 1
            const Bytes c2 = make_content(len, static_cast<size_t>(len) + 1, static_cast<int>(rnd(4)));
            check_call(c2, len, static_cast<size_t>(len) + 1, static_cast<int>(rnd(4)), true, "legacy");
        }
    }
    // 4. cap == 0: the buffer pointer is the first byte of a PROT_NONE page (any access faults).
    for(uint32_t len : {0u, 1u, 2u, 255u, 100000u}) {
        const long a0 = g_alloc;
        r11c::unicode2utf8_bounded(reinterpret_cast<char*>(g_region + 2 * g_page), len, 0);
        ++S.calls; ++S.cap0;
        if(g_alloc != a0) fail("cap=0 allocated");
    }
    // 5. Allocation failure: buffer must stay unchanged, log_e called, nothing freed.
    for(uint32_t n : {5u, 86u, 126u}) {
        std::vector<uint16_t> units(n, 0x4E2D);
        uint32_t len = 0;
        const Bytes c = pattern_content(units, false, true, 256, &len);
        if(len > 255) len = 255;
        Bytes b(c.begin(), c.begin() + 256);
        b[len] = 0;
        const Bytes before = b;
        const long e0 = g_logE, f0 = g_free;
        g_failNext = 1;
        r11c::unicode2utf8_bounded(reinterpret_cast<char*>(b.data()), len, 256);
        ++S.calls; ++S.oom;
        if(b != before || g_logE != e0 + 1 || g_free != f0) fail("allocation failure path: buffer changed / no log_e / free called");
    }
    std::printf("UNIT {\"seed\":%llu,\"iterations\":%ld,\"sweep_calls\":%ld,\"parser256_calls\":%ld,\"calls\":%ld,"
                "\"fit\":%ld,\"truncated\":%ld,\"nonempty_truncated\":%ld,\"contract_violation_calls\":%ld,\"cap0_calls\":%ld,"
                "\"legacy_calls\":%ld,\"oom_calls\":%ld,\"oracle_checked\":%ld,\"model_equals_r11b_oracle\":%ld,"
                "\"fitting_identical_to_r11b\":%ld,\"utf8_valid\":%ld,\"utf8_valid_with_surrogate_codepoints\":%ld,"
                "\"utf8_invalid\":%ld,\"placements\":[%ld,%ld,%ld,%ld],\"max_len\":%ld,\"max_cap\":%ld,"
                "\"alloc\":%ld,\"free\":%ld,\"log_e\":%ld,\"failures\":%ld}\n",
                static_cast<unsigned long long>(seed), iterations, sweep, parser, S.calls, S.fit, S.truncated,
                S.nonempty_truncated, S.contract, S.cap0, S.legacy, S.oom, S.oracle_checked, S.model_vs_oracle,
                S.oracle_identical, S.utf8_valid, S.utf8_surrogate, S.utf8_invalid, S.placement[0], S.placement[1],
                S.placement[2], S.placement[3], S.max_len, S.max_cap, g_alloc, g_free, g_logE, S.failures);
    for(const std::string& f : g_fail) std::printf("FAIL %s\n", f.c_str());
    munmap(g_region, 3 * g_page);
    return S.failures ? 1 : 0;
}
