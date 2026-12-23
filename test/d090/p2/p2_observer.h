// VOX-D090-07 / P2 — observation helpers for the thin Audio::unicode2utf8 wrapper.
//
// Inserted by test/d090/p2/p2_verify.py into the generated P2 translation unit,
// after the production extracts and before the (unchanged) P1 harness body.
// The production body of Audio::unicode2utf8 (Audio.cpp) is emitted verbatim and
// renamed to Audio::p2_real_unicode2utf8 by a macro around the extract only; the
// P1 stub line is replaced by a one-line wrapper that calls:
//   p2obs::before(buff, len)  -> logs the call and the input bytes (read-only)
//   p2_real_unicode2utf8(buff, len)  (production code, unchanged)
//   p2obs::after(buff)        -> logs the resulting C string (read-only, <= 256 B)
// Neither helper writes to buff or changes control flow. Output goes to stderr
// (unbuffered) so that a sanitizer abort inside the production call keeps the
// "before" line in the log.

namespace p2obs {
long g_calls = 0;

void hex(const char* p, size_t n) {
    for(size_t i = 0; i < n; ++i) std::fprintf(stderr, "%02x", static_cast<unsigned>(static_cast<uint8_t>(p[i])));
}

void before(const char* buff, uint32_t len) {
    ++g_calls;
    std::fprintf(stderr, "P2_UNICODE_CALL n=%ld len=%u in=", g_calls, static_cast<unsigned>(len));
    hex(buff, len);
    std::fprintf(stderr, "\n");
}

void after(const char* buff) {
    // Production writes buff[m] = 0; m < 256 whenever this line is reached under ASan.
    const size_t n = strnlen(buff, 256);
    std::fprintf(stderr, "P2_UNICODE_RET n=%ld out_strlen=%zu out=", g_calls, n);
    hex(buff, n);
    std::fprintf(stderr, "\n");
}
}  // namespace p2obs
