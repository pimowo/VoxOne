// VOX-D090-08 / R11C — observation helpers for the thin unicode2utf8_bounded wrapper.
//
// Inserted by test/d090/r11c/r11c_verify.py into the generated parser translation
// unit after the harness body. The production body of the file-static
// unicode2utf8_bounded (src/audioI2S/Audio.cpp, R11C) is emitted verbatim and
// renamed to r11c_real_unicode2utf8_bounded by a macro around that extract only;
// the parser's call resolves to a one-line wrapper that calls:
//   r11cobs::before(buff, len, cap) -> logs len, cap and the input bytes buff[0..len] (read-only)
//   r11c_real_unicode2utf8_bounded(buff, len, cap)   (production code, unchanged)
//   r11cobs::after(buff, len, cap)  -> logs strnlen(buff, cap), whether a NUL lies inside cap,
//                                      and buff[0..max(strlen, len)] clamped to cap (read-only)
// Only bytes that are initialised in the parser's value[256] are read: the input
// (fs bytes + terminator value[fs]) before the call; input and written result after.
// Neither helper writes to buff or changes control flow. Output goes to stderr
// (unbuffered) so that a sanitizer abort inside the production call keeps the
// "before" line in the log.

namespace r11cobs {
long g_calls = 0;

void hex(const char* p, size_t n) {
    for(size_t i = 0; i < n; ++i) std::fprintf(stderr, "%02x", static_cast<unsigned>(static_cast<uint8_t>(p[i])));
}

void before(const char* buff, uint32_t len, size_t cap) {
    ++g_calls;
    const size_t n = (static_cast<size_t>(len) < cap) ? static_cast<size_t>(len) + 1 : cap;
    std::fprintf(stderr, "R11C_UNICODE_CALL n=%ld len=%u cap=%zu in=", g_calls, static_cast<unsigned>(len), cap);
    hex(buff, n);
    std::fprintf(stderr, "\n");
}

void after(const char* buff, uint32_t len, size_t cap) {
    const size_t s = strnlen(buff, cap);
    size_t n = (s > static_cast<size_t>(len) ? s : static_cast<size_t>(len)) + 1;
    if(n > cap) n = cap;
    std::fprintf(stderr, "R11C_UNICODE_RET n=%ld out_strlen=%zu nul_in_cap=%d cap=%zu region=", g_calls, s, s < cap ? 1 : 0, cap);
    hex(buff, n);
    std::fprintf(stderr, "\n");
}
}  // namespace r11cobs
