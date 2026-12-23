// VOX-D090-01 / P1 — harness body appended after the production extracts.
//
// Contents:
//   * recorders for the production weak callbacks (audio_info, audio_id3*),
//   * the single NON-PRODUCTION parser dependency stub Audio::unicode2utf8
//     (replacing it with production code is P2, deliberately out of P1),
//   * a deterministic data source (HTTP socket model / local file model),
//   * the P1 scheduler that mirrors Audio::processWebFile() + readAudioHeader()
//     for the header phase (see the mapping table below),
//   * ring / exact-window parser invocation, observation, guards,
//   * control commands used by p1_adapter.py (A2/A4 self-tests).
//
// Scheduler ↔ production mapping (src/audioI2S/Audio.cpp, SHA256 checked by the
// generator; line numbers are those of the verified revision):
//   setDefaults subset (m_f_exthdr, m_audioDataStart/Size, m_contentlength,
//     m_controlCounter, m_ID3Size reset, InBuff.resetBuffer)   :519-583 (:526,:553,:562-563,:574,:577,:580)
//   InBuff.init + changeMaxBlockSize(1600) (initInBuff)        :403-411
//   initializeDecoder MP3: changeMaxBlockSize(m_frameSizeMP3)  :3641-3645
//   connection: m_contentlength, m_controlCounter=0,
//     m_f_firstCall=true (HTTP :3618-3626, local :758-766)
//   Audio::loop -> AUDIO_DATA && ST_WEBFILE -> processWebFile  :2345-2367
//   processWebFile first call (f_stream/byteCounter reset)     :2912-2918
//   contentlength guard                                        :2920
//   availableBytes (local: available/position/localFileAtEnd;
//     web: _client->available())                               :2922-2936
//   chunked transfer                                           :2939-2944  (OUT OF P1, rejected)
//   slowStreamDetection (log only, no control effect)          :2947-2949  (not modelled)
//   permittedBytes = webFileReadLimit(...)                     :2951-2952
//   local read request (localFileReadRequest) + readClient     :2954-2976
//   web read: min(writeSpace, available, permitted) + readClient :2977-2982
//   int16_t bytesAddedToBuffer, byteCounter, bytesWritten      :2953, :2984-2990
//   webFileDataComplete / localFileAtEnd                       :2992-3001
//   one-time f_stream gate (filled > maxFrameSize || complete) :3003-3010
//   header: headerBytes = min(bufferFilled, maxFrameSize) (MP3) :3013-3019
//   readAudioHeader MP3: read_ID3_Header(getReadPtr(), bytes);
//     res<0 -> m_controlCounter=100, eofHeader=true           :1339-1346
//   isRunning() check (harness: always running)                :1370-1373
//   InBuff.bytesWasRead(readAudioHeader(headerBytes)); return  :3020-3021
// Decoding is not requested while m_controlCounter != 100 (requestAudioDecode
// only at :3028/:3058), so no concurrent ring consumer exists in this phase.

// ---------------------------------------------------------------------------
// Production weak callbacks: harness recorders.
namespace p1obs {
std::vector<std::string> g_titles, g_artists, g_albums, g_data;
long g_unicodeStubCalls = 0;
}
void audio_info(const char*) { ++p1fake::g_audioInfoCalls; }
void audio_id3data(const char* x) { p1obs::g_data.emplace_back(x); }
void audio_id3artist(const char* x) { p1obs::g_artists.emplace_back(x); }
void audio_id3album(const char* x) { p1obs::g_albums.emplace_back(x); }
void audio_id3title(const char* x) { p1obs::g_titles.emplace_back(x); }

// NON-PRODUCTION STUB (P1 scope): production Audio::unicode2utf8 is replaced
// by P2. The stub only counts calls; it cannot influence the parser's return
// value or state, only the text delivered to callbacks.
void Audio::unicode2utf8(char*, uint32_t) { ++p1obs::g_unicodeStubCalls; }

namespace p1 {

[[noreturn]] void usage(const char* message) {
    std::fprintf(stderr, "P1 usage error: %s\n", message);
    std::exit(2);
}

std::string jsonEscape(const std::string& in) {
    std::string out;
    for(unsigned char c : in) {
        if(c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if(c < 0x20 || c >= 0x7f) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); out += b; }
        else out += static_cast<char>(c);
    }
    return out;
}

struct Options {
    std::string command;
    std::string fixture;
    size_t syntheticBytes = 0;
    std::string capacity = "dram";   // small | dram | psram
    size_t smallBytes = 4096;
    std::string mode = "ring";       // ring | window
    std::string source = "web";      // web | local
    std::string parser = "id3";      // id3 | probe
    std::vector<size_t> schedule{2920};
    bool cycle = false;
    size_t maxTicks = 5000000;
    size_t stallLimit = 64;
    long long expectAudioStart = -1;
    long long contentLength = -1;
    std::string probeMode = "consume";  // consume | exceed | stall
    size_t probeConsume = 1000;
    size_t probeExceed = 1;
    size_t probeFinishAfter = 0;
    bool stopOnViolation = false;
    std::string trace;
    size_t len = 0;
    size_t index = 0;
};

size_t parseSize(const std::string& s) {
    if(s.empty()) usage("empty number");
    char* end = nullptr;
    errno = 0;
    unsigned long long v = std::strtoull(s.c_str(), &end, 10);
    if(errno || *end) usage(("bad number: " + s).c_str());
    return static_cast<size_t>(v);
}

std::vector<size_t> parseSchedule(const std::string& spec) {
    std::vector<size_t> out;
    size_t start = 0;
    while(start <= spec.size()) {
        size_t comma = spec.find(',', start);
        std::string item = spec.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        size_t star = item.find('*');
        size_t value = parseSize(item.substr(0, star));
        size_t repeat = star == std::string::npos ? 1 : parseSize(item.substr(star + 1));
        // Production stores readClient()'s result in int16_t (Audio.cpp:2953); a
        // larger single delivery would exercise that truncation, not P1.
        if(value > 32767) usage("schedule value > 32767 (int16_t bytesAddedToBuffer)");
        for(size_t i = 0; i < repeat; ++i) out.push_back(value);
        if(comma == std::string::npos) break;
        start = comma + 1;
    }
    if(out.empty()) usage("empty schedule");
    return out;
}

Options parseOptions(int argc, char** argv) {
    if(argc < 2) usage("missing command");
    Options o;
    o.command = argv[1];
    for(int i = 2; i < argc; ++i) {
        std::string key = argv[i];
        auto value = [&]() -> std::string {
            if(i + 1 >= argc) usage(("missing value for " + key).c_str());
            return argv[++i];
        };
        if(key == "--fixture") o.fixture = value();
        else if(key == "--synthetic-bytes") o.syntheticBytes = parseSize(value());
        else if(key == "--capacity") o.capacity = value();
        else if(key == "--small-bytes") o.smallBytes = parseSize(value());
        else if(key == "--mode") o.mode = value();
        else if(key == "--source") o.source = value();
        else if(key == "--parser") o.parser = value();
        else if(key == "--schedule") o.schedule = parseSchedule(value());
        else if(key == "--cycle") o.cycle = true;
        else if(key == "--max-ticks") o.maxTicks = parseSize(value());
        else if(key == "--stall-limit") o.stallLimit = parseSize(value());
        else if(key == "--expect-audio-start") o.expectAudioStart = static_cast<long long>(parseSize(value()));
        else if(key == "--content-length") o.contentLength = static_cast<long long>(parseSize(value()));
        else if(key == "--probe-mode") o.probeMode = value();
        else if(key == "--probe-consume") o.probeConsume = parseSize(value());
        else if(key == "--probe-exceed") o.probeExceed = parseSize(value());
        else if(key == "--probe-finish-after") o.probeFinishAfter = parseSize(value());
        else if(key == "--stop-on-violation") o.stopOnViolation = true;
        else if(key == "--trace") o.trace = value();
        else if(key == "--len") o.len = parseSize(value());
        else if(key == "--index") o.index = parseSize(value());
        else usage(("unknown option " + key).c_str());
    }
    if(o.mode != "ring" && o.mode != "window") usage("--mode ring|window");
    if(o.source != "web" && o.source != "local") usage("--source web|local");
    if(o.parser != "id3" && o.parser != "probe") usage("--parser id3|probe");
    if(o.capacity != "small" && o.capacity != "dram" && o.capacity != "psram") usage("--capacity small|dram|psram");
    // getReadPtr() copies up to maxBlockSize bytes from the ring start into the
    // reserve; a ring smaller than one maximum block is not a valid production
    // configuration.
    if(o.capacity == "small" && o.smallBytes < 2 * 1600) usage("--small-bytes must be >= 3200");
    return o;
}

// ---------------------------------------------------------------------------
// Ring setup: production API sequence only.
size_t expectedCapacity(const Options& o) {
    if(o.capacity == "psram") return voxone::audio_runtime::kPsramInputBufferBytes;
    if(o.capacity == "dram") return voxone::audio_runtime::kDramInputBufferBytes;
    return o.smallBytes;
}

size_t setupRing(AudioBuffer& ring, const Options& o, uint16_t mp3FrameSize) {
    p1fake::g_supportsPsram = o.capacity == "psram";
    p1fake::g_psramInitResult = true;
    // Audio::setBufsize(rambuf_sz, -1) is the production API for the DRAM size.
    if(o.capacity == "small") ring.setBufsize(static_cast<int>(o.smallBytes), -1);
    const size_t size = ring.init();                       // Audio.cpp:405
    ring.changeMaxBlockSize(1600);                         // Audio.cpp:410
    ring.resetBuffer();                                    // Audio.cpp:526
    ring.changeMaxBlockSize(mp3FrameSize);                 // Audio.cpp:3644
    return size;
}

// Deterministic stream pattern for self-tests (period unrelated to capacities).
inline uint8_t patternByte(uint64_t i) {
    uint64_t x = (i + 0x9e3779b97f4a7c15ull) * 0xbf58476d1ce4e5b9ull;
    return static_cast<uint8_t>((x >> 29) ^ (i >> 7));
}

// Exact window: exactly len bytes in a dedicated heap block. ASan places its
// redzone immediately after the requested size; nothing beyond len is
// readable without a report. DIAGNOSTIC INSTRUMENTATION ONLY: this is not the
// production memory layout (production hands the parser getReadPtr()).
// len == 0: ASan backs malloc(0) with one addressable byte (found by control
// A4-window-overread-0 in run1), so an empty window is represented by the
// one-past-the-end pointer of a 1-byte block: no byte is addressable.
struct ExactWindow {
    uint8_t* block = nullptr;
    uint8_t* data = nullptr;
    ExactWindow(const uint8_t* src, size_t len) {
        block = static_cast<uint8_t*>(std::malloc(len ? len : 1));
        if(!block) { std::fprintf(stderr, "window allocation failed\n"); std::exit(3); }
        if(len) std::memcpy(block, src, len);
        data = len ? block : block + 1;
    }
    ~ExactWindow() { std::free(block); }
    ExactWindow(const ExactWindow&) = delete;
    ExactWindow& operator=(const ExactWindow&) = delete;
};

// ---------------------------------------------------------------------------
// Data source models (harness-owned: they only deliver bytes).
struct Source {
    std::vector<uint8_t> data;
    size_t arrived = 0;   // web: bytes delivered into the socket so far
    size_t position = 0;  // bytes handed to readClient so far
    size_t socketAvailable() const { return arrived - position; }
    void arrive(size_t n) { arrived = std::min(data.size(), arrived + n); }
    int read(uint8_t* buffer, size_t length, bool web) {
        size_t limit = web ? socketAvailable() : data.size() - position;
        size_t n = std::min(length, limit);
        if(n) std::memcpy(buffer, data.data() + position, n);
        position += n;
        return static_cast<int>(n);
    }
};

std::vector<uint8_t> loadData(const Options& o) {
    std::vector<uint8_t> data;
    if(!o.fixture.empty()) {
        std::ifstream input(o.fixture, std::ios::binary);
        if(!input) usage("cannot open fixture");
        data.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    } else if(o.syntheticBytes) {
        data.resize(o.syntheticBytes);
        for(size_t i = 0; i < data.size(); ++i) data[i] = patternByte(i);
    } else {
        usage("--fixture or --synthetic-bytes required");
    }
    if(data.empty()) usage("empty data");
    return data;
}

// ---------------------------------------------------------------------------
// The P1 scenario: processWebFile header phase.
struct Run {
    Options o;
    FILE* trace = nullptr;
    Audio& host;
    AudioBuffer ring;
    Source source;
    size_t capacity = 0;
    // processWebFile statics / members (Audio.cpp:2907-2909, AudioEx.h:612-613)
    bool m_f_firstCall = true;
    bool m_webFileDataComplete = false;
    bool f_stream = false;
    uint32_t byteCounter = 0;
    // observation
    uint64_t absConsumed = 0;
    size_t steps = 0, ticks = 0, stallStreak = 0;
    size_t violations = 0, readWraps = 0, writeWraps = 0, reserveCopyCalls = 0;
    size_t minLen = SIZE_MAX, maxLen = 0, callsBelowMax = 0, zeroLenCalls = 0;
    size_t probeTotal = 0;
    long long firstCallTick = -1;
    std::string redReason;
    bool done = false;

    explicit Run(const Options& options, Audio& h) : o(options), host(h) {}

    int callParser(uint8_t* data, size_t len) {
        if(o.parser == "id3") return host.read_ID3_Header(data, len);
        if(o.probeMode == "stall") return 0;
        if(o.probeMode == "exceed") return static_cast<int>(len + o.probeExceed);
        size_t request = std::min(len, o.probeConsume);
        probeTotal += request;
        if(o.probeFinishAfter && probeTotal >= o.probeFinishAfter) host.m_controlCounter = 100;
        return static_cast<int>(request);
    }

    void checkRingInvariant(const char* where) {
        const size_t filled = ring.bufferFilled();
        const size_t free = ring.freeSpace();
        if(filled + free != capacity - 1 || ring.writeSpace() > free) {
            char b[256];
            std::snprintf(b, sizeof(b), "RING_INVARIANT at %s filled=%zu free=%zu writeSpace=%zu capacity=%zu",
                          where, filled, free, ring.writeSpace(), capacity);
            redReason = b;
            done = true;
        }
    }

    void tick() {
        ++ticks;
        const size_t deliveryIndex = ticks - 1;
        size_t delivery = deliveryIndex < o.schedule.size() ? o.schedule[deliveryIndex]
                         : o.cycle ? o.schedule[deliveryIndex % o.schedule.size()] : o.schedule.back();
        if(o.source == "web") source.arrive(delivery);

        const uint32_t maxFrameSize = ring.getMaxBlockSize();                     // :2906
        if(m_f_firstCall) {                                                        // :2912-2918
            m_f_firstCall = false;
            m_webFileDataComplete = false;
            f_stream = false;
            byteCounter = 0;
        }
        if(!host.m_contentlength) { redReason = "CONFIG webfile without contentlength"; done = true; return; } // :2920

        uint32_t availableBytes = 0;                                               // :2922-2936
        bool localFileAtEnd = false;
        if(o.source == "local") {
            availableBytes = static_cast<uint32_t>(source.data.size() - source.position);
            localFileAtEnd = voxone::audio::localFileAtEnd(host.m_contentlength, source.data.size(),
                                                           source.position, availableBytes);
        } else {
            availableBytes = static_cast<uint32_t>(source.socketAvailable());
        }
        const uint32_t permittedBytes = voxone::audio::webFileReadLimit(          // :2951-2952
            host.m_contentlength, byteCounter, host.m_audioDataStart, host.m_audioDataSize);
        int16_t bytesAddedToBuffer = 0;                                            // :2953
        const uint32_t writePosBefore = ring.getWritePos();
        if(o.source == "local") {                                                  // :2954-2976
            const uint32_t totalFreeSpace = static_cast<uint32_t>(ring.freeSpace());
            const uint32_t contiguousWriteSpace = static_cast<uint32_t>(ring.writeSpace());
            availableBytes = voxone::audio::localFileReadRequest(availableBytes, contiguousWriteSpace,
                                                                  totalFreeSpace, permittedBytes);
            bytesAddedToBuffer = static_cast<int16_t>(source.read(ring.getWritePtr(), availableBytes, false));
        } else {                                                                   // :2977-2982
            availableBytes = std::min(static_cast<uint32_t>(ring.writeSpace()), availableBytes);
            availableBytes = std::min(permittedBytes, availableBytes);
            bytesAddedToBuffer = static_cast<int16_t>(source.read(ring.getWritePtr(), availableBytes, true));
        }
        if(bytesAddedToBuffer > 0) {                                               // :2984-2990
            byteCounter += bytesAddedToBuffer;
            ring.bytesWritten(bytesAddedToBuffer);
        }
        const uint32_t writePosAfter = ring.getWritePos();
        if(bytesAddedToBuffer > 0 && writePosAfter <= writePosBefore) ++writeWraps;

        const bool countedBodyComplete = voxone::audio::webFileDataComplete(       // :2992-3001
            host.m_contentlength, byteCounter, host.m_audioDataStart, host.m_audioDataSize);
        if(countedBodyComplete || localFileAtEnd) m_webFileDataComplete = true;

        const size_t filledAfterWrite = ring.bufferFilled();
        if((filledAfterWrite > maxFrameSize || m_webFileDataComplete) && !f_stream) f_stream = true; // :3003-3008

        if(trace) std::fprintf(trace,
            "{\"t\":%zu,\"delivery\":%zu,\"read_request\":%u,\"added\":%d,\"filled\":%zu,\"complete\":%d,\"f_stream\":%d",
            ticks, delivery, availableBytes, static_cast<int>(bytesAddedToBuffer), filledAfterWrite,
            int(m_webFileDataComplete), int(f_stream));

        if(!f_stream || host.m_controlCounter == 100) {                            // :3010, :3013
            if(trace) std::fprintf(trace, ",\"call\":null}\n");
            checkRingInvariant("tick");
            if(host.m_controlCounter == 100) done = true;
            return;
        }

        // Header phase: one parser call per processWebFile call.
        const size_t filledBefore = ring.bufferFilled();
        const uint32_t headerBytes = static_cast<uint32_t>(std::min(filledBefore, static_cast<size_t>(maxFrameSize))); // :3017-3018
        const uint32_t readPosBefore = ring.getReadPos();
        const bool reserveCopy = capacity - readPosBefore < maxFrameSize;
        const int stateBefore = host.m_controlCounter;
        if(firstCallTick < 0) firstCallTick = static_cast<long long>(ticks);

        uint8_t* readPtr = ring.getReadPtr();                                      // :1340 (getReadPtr side effect kept)
        int res;
        if(o.mode == "window") {
            ExactWindow window(readPtr, headerBytes);
            res = callParser(window.data, headerBytes);
        } else {
            res = callParser(readPtr, headerBytes);
        }
        size_t bytesReaded = 0;                                                    // :1339-1346
        if(res >= 0) bytesReaded = static_cast<size_t>(res);
        else { host.m_controlCounter = 100; host.eofHeader = true; }
        ring.bytesWasRead(bytesReaded);                                            // :3020
        const size_t consumed = filledBefore - ring.bufferFilled();
        const uint32_t readPosAfter = ring.getReadPos();
        const bool readWrap = consumed > 0 && readPosAfter < readPosBefore;
        if(readWrap) ++readWraps;
        if(reserveCopy) ++reserveCopyCalls;
        const int stateAfter = host.m_controlCounter;
        ++steps;
        minLen = std::min(minLen, static_cast<size_t>(headerBytes));
        maxLen = std::max(maxLen, static_cast<size_t>(headerBytes));
        if(headerBytes < maxFrameSize) ++callsBelowMax;
        if(headerBytes == 0) ++zeroLenCalls;
        const bool exceeded = res >= 0 && static_cast<size_t>(res) > headerBytes;
        if(exceeded) ++violations;

        if(trace) std::fprintf(trace,
            ",\"call\":{\"step\":%zu,\"state_before\":%d,\"state_after\":%d,\"len\":%u,\"filled_before\":%zu,"
            "\"requested\":%d,\"consumed\":%zu,\"abs_before\":%llu,\"read_pos_before\":%u,\"read_pos_after\":%u,"
            "\"write_pos\":%u,\"reserve_copy\":%d,\"read_wrap\":%d,\"violation\":%s}}\n",
            steps, stateBefore, stateAfter, headerBytes, filledBefore, res, consumed,
            static_cast<unsigned long long>(absConsumed), readPosBefore, readPosAfter, ring.getWritePos(),
            int(reserveCopy), int(readWrap), exceeded ? "\"REQUEST_EXCEEDS_LEN\"" : "null");
        if(exceeded) {
            std::fprintf(stderr,
                "GUARD REQUEST_EXCEEDS_LEN step=%zu tick=%zu state=%d->%d len=%u requested=%d consumed=%zu abs=%llu\n",
                steps, ticks, stateBefore, stateAfter, headerBytes, res, consumed,
                static_cast<unsigned long long>(absConsumed));
            if(o.stopOnViolation) { redReason = "REQUEST_EXCEEDS_LEN"; done = true; }
        }
        absConsumed += consumed;

        const bool progress = consumed > 0 || stateAfter != stateBefore || bytesAddedToBuffer > 0;
        stallStreak = progress ? 0 : stallStreak + 1;
        if(stallStreak > o.stallLimit) {
            char b[200];
            std::snprintf(b, sizeof(b), "NO_PROGRESS state=%d len=%u streak=%zu tick=%zu",
                          stateAfter, headerBytes, stallStreak, ticks);
            redReason = b;
            done = true;
        }
        checkRingInvariant("call");
        if(stateAfter == 100) done = true;
    }
};

int runCommand(const Options& o) {
    static Audio host;  // static storage: zero-initialised, then default member initialisers
    Run run(o, host);
    run.source.data = loadData(o);
    if(!o.trace.empty()) {
        run.trace = std::fopen(o.trace.c_str(), "w");
        if(!run.trace) usage("cannot open trace");
    }
    run.capacity = setupRing(run.ring, o, static_cast<uint16_t>(host.m_frameSizeMP3));
    if(run.capacity != expectedCapacity(o)) {
        std::fprintf(stderr, "ring capacity %zu != expected %zu\n", run.capacity, expectedCapacity(o));
        return 1;
    }
    // setDefaults subset (Audio.cpp:553,562-563,574,577,580).
    host.m_f_exthdr = false;
    host.m_audioDataStart = 0;
    host.m_audioDataSize = 0;
    host.m_contentlength = 0;
    host.m_controlCounter = 0;
    host.m_ID3Size = 0;
    // Connection established (HTTP :3618-3626 / local :758-766).
    host.m_contentlength = static_cast<uint32_t>(o.contentLength >= 0 ? o.contentLength : run.source.data.size());
    host.m_controlCounter = 0;
    run.m_f_firstCall = true;

    while(!run.done) {
        if(run.ticks >= o.maxTicks) { run.redReason = "MAX_TICKS"; break; }
        run.tick();
    }

    // Expectation (only if requested).
    bool expectationOk = true;
    std::string expectation = "none";
    if(o.expectAudioStart >= 0 && run.redReason.empty()) {
        const size_t expect = static_cast<size_t>(o.expectAudioStart);
        const bool reached = host.m_controlCounter == 100;
        bool positionOk = run.absConsumed == expect;
        bool mpegSync = expect + 1 < run.source.data.size() && run.source.data[expect] == 0xff &&
                        (run.source.data[expect + 1] & 0xe0) == 0xe0;
        // FIFO integrity: bytes at the production read pointer equal the source
        // bytes at the absolute consumed offset.
        size_t compare = std::min<size_t>(run.ring.bufferFilled(), 4);
        bool fifoOk = compare > 0;
        const uint8_t* p = run.ring.getReadPtr();
        for(size_t i = 0; i < compare; ++i)
            if(run.absConsumed + i >= run.source.data.size() || p[i] != run.source.data[run.absConsumed + i]) fifoOk = false;
        expectationOk = reached && positionOk && mpegSync && fifoOk;
        char b[256];
        std::snprintf(b, sizeof(b), "reached=%d position=%llu expected=%zu mpeg_sync_at_expected=%d ring_bytes_match_source=%d",
                      int(reached), static_cast<unsigned long long>(run.absConsumed), expect, int(mpegSync), int(fifoOk));
        expectation = b;
    }
    const bool lockBalanced = p1fake::g_lockDepth == 0;
    const bool pass = run.redReason.empty() && run.violations == 0 && expectationOk && lockBalanced;
    std::printf("SUMMARY {\"result\":\"%s\",\"red_reason\":\"%s\",\"provenance_digest\":\"%s\",\"mode\":\"%s\","
                "\"source\":\"%s\",\"parser\":\"%s\",\"capacity\":%zu,\"max_block\":%u,\"content_length\":%u,"
                "\"ticks\":%zu,\"parser_calls\":%zu,\"first_call_tick\":%lld,\"state\":%d,\"abs_consumed\":%llu,"
                "\"audio_data_start\":%u,\"audio_data_size\":%zu,\"violations\":%zu,\"read_wraps\":%zu,"
                "\"write_wraps\":%zu,\"reserve_copy_calls\":%zu,\"min_len\":%zu,\"max_len\":%zu,"
                "\"calls_len_below_max\":%zu,\"zero_len_calls\":%zu,\"bytes_received\":%u,\"expectation\":\"%s\","
                "\"unicode2utf8_stub_calls\":%ld,\"callbacks\":{\"title\":%zu,\"artist\":%zu,\"album\":%zu,\"data\":%zu},"
                "\"log_e\":%ld,\"lock_balanced\":%d,\"max_lock_depth\":%ld}\n",
                pass ? "PASS" : "RED", jsonEscape(run.redReason).c_str(), P1_PROVENANCE_DIGEST, o.mode.c_str(),
                o.source.c_str(), o.parser.c_str(), run.capacity, static_cast<unsigned>(run.ring.getMaxBlockSize()),
                static_cast<unsigned>(host.m_contentlength), run.ticks, run.steps, run.firstCallTick,
                host.m_controlCounter, static_cast<unsigned long long>(run.absConsumed),
                static_cast<unsigned>(host.m_audioDataStart), static_cast<size_t>(host.m_audioDataSize),
                run.violations, run.readWraps, run.writeWraps, run.reserveCopyCalls,
                run.minLen == SIZE_MAX ? 0 : run.minLen, run.maxLen, run.callsBelowMax, run.zeroLenCalls,
                run.byteCounter, jsonEscape(expectation).c_str(), p1obs::g_unicodeStubCalls,
                p1obs::g_titles.size(), p1obs::g_artists.size(), p1obs::g_albums.size(), p1obs::g_data.size(),
                p1fake::g_logErrors, int(lockBalanced), p1fake::g_maxLockDepth);
    for(const auto& x : p1obs::g_titles) std::printf("CALLBACK title=\"%s\"\n", jsonEscape(x).c_str());
    for(const auto& x : p1obs::g_artists) std::printf("CALLBACK artist=\"%s\"\n", jsonEscape(x).c_str());
    for(const auto& x : p1obs::g_albums) std::printf("CALLBACK album=\"%s\"\n", jsonEscape(x).c_str());
    if(run.trace) std::fclose(run.trace);
    return pass ? 0 : 1;
}

// ---------------------------------------------------------------------------
// A2: contract of the production ring (no parser involved).
struct SelfTest {
    int failures = 0;
    void check(const char* name, bool ok, const std::string& detail = "") {
        std::printf("CHECK %-44s %s %s\n", name, ok ? "PASS" : "FAIL", detail.c_str());
        if(!ok) ++failures;
    }
};

std::string fmt(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof(b), f, a);
    va_end(a);
    return b;
}

int bufferSelfTest(const Options& o) {
    static Audio host;
    SelfTest t;
    AudioBuffer ring;
    const size_t cap = setupRing(ring, o, static_cast<uint16_t>(host.m_frameSizeMP3));
    const size_t mbs = ring.getMaxBlockSize();
    t.check("init_capacity", cap == expectedCapacity(o), fmt("init()=%zu expected=%zu", cap, expectedCapacity(o)));
    t.check("init_psram_flag", ring.havePSRAM() == (o.capacity == "psram") && ring.isInitialized(),
            fmt("havePSRAM=%d", int(ring.havePSRAM())));
    t.check("max_block_1600", mbs == 1600, fmt("getMaxBlockSize=%zu", mbs));
    t.check("empty_state", ring.bufferFilled() == 0 && ring.freeSpace() == cap - 1 && ring.writeSpace() == cap - 1 &&
            ring.getReadPos() == 0 && ring.getWritePos() == 0,
            fmt("filled=%zu free=%zu ws=%zu", ring.bufferFilled(), ring.freeSpace(), ring.writeSpace()));

    uint64_t written = 0, consumedTotal = 0;
    auto writeN = [&](size_t n) {
        uint8_t* w = ring.getWritePtr();
        for(size_t i = 0; i < n; ++i) w[i] = patternByte(written + i);
        ring.bytesWritten(n);
        written += n;
    };
    // Fill to capacity.
    while(ring.writeSpace() > 0) writeN(std::min<size_t>(ring.writeSpace(), 1009));
    t.check("fill_to_capacity", written == cap - 1 && ring.bufferFilled() == cap - 1 && ring.freeSpace() == 0 &&
            ring.writeSpace() == 0, fmt("written=%llu filled=%zu", (unsigned long long)written, ring.bufferFilled()));
    // No space: an advance must be refused (clamped to 0) and reported.
    {
        const long logBefore = p1fake::g_logErrors;
        const uint32_t wp = ring.getWritePos();
        p1fake::g_quietLogs = true;
        ring.bytesWritten(1);
        p1fake::g_quietLogs = false;
        t.check("no_space_write_refused", ring.getWritePos() == wp && ring.bufferFilled() == cap - 1 &&
                p1fake::g_logErrors == logBefore + 1, fmt("write_pos=%u log_e=+%ld", ring.getWritePos(),
                p1fake::g_logErrors - logBefore));
    }
    // Partial write: drain 300 bytes then request a larger advance than writeSpace.
    auto readN = [&](size_t n, const char* name) {
        const size_t filled = ring.bufferFilled();
        const uint32_t rp = ring.getReadPos();
        uint8_t* r = ring.getReadPtr();
        size_t visible = std::min(filled, mbs);
        bool ok = true;
        for(size_t i = 0; i < visible; ++i) if(r[i] != patternByte(consumedTotal + i)) { ok = false; break; }
        if(!ok) t.check(name, false, fmt("FIFO mismatch at abs=%llu read_pos=%u", (unsigned long long)consumedTotal, rp));
        ring.bytesWasRead(n);
        const size_t eaten = std::min(n, filled);
        consumedTotal += eaten;
        if(ring.getReadPos() != (rp + eaten) % cap) {
            t.check(name, false, fmt("read_pos %u != (%u+%zu)%%cap", ring.getReadPos(), rp, eaten));
            ok = false;
        }
        if(ring.bufferFilled() != filled - eaten) {
            t.check(name, false, fmt("filled %zu != %zu-%zu", ring.bufferFilled(), filled, eaten));
            ok = false;
        }
        return ok;
    };
    readN(300, "drain_300");
    {
        const size_t ws = ring.writeSpace();
        const size_t filled = ring.bufferFilled();
        uint8_t* w = ring.getWritePtr();
        for(size_t i = 0; i < ws; ++i) w[i] = patternByte(written + i);
        p1fake::g_quietLogs = true;
        const long logBefore = p1fake::g_logErrors;
        ring.bytesWritten(ws + 10);
        p1fake::g_quietLogs = false;
        written += ws;
        t.check("partial_write_clamped", ws > 0 && ring.bufferFilled() == filled + ws && p1fake::g_logErrors == logBefore + 1,
                fmt("writeSpace=%zu filled=%zu->%zu", ws, filled, ring.bufferFilled()));
    }
    // FIFO + wrap stress with varying sizes, across the end of the ring.
    const size_t readSizes[] = {1, 255, 256, 1599, 1600, 1601, 7, 4093, 3, 512};
    const size_t writeSizes[] = {1460, 2920, 1, 1024, 4096, 6, 17, 4380, 300};
    size_t ri = 0, wi = 0, readWraps = 0, writeWraps = 0, reserveViews = 0, iterations = 0;
    bool fifoOk = true, invariantOk = true, wsOk = true;
    while((readWraps < 3 || writeWraps < 3 || reserveViews < 3) && iterations < 2000000) {
        ++iterations;
        const size_t ws = ring.writeSpace();
        const size_t want = std::min(ws, writeSizes[wi++ % 9]);
        const uint32_t wp = ring.getWritePos();
        if(want) writeN(want);
        if(want && ring.getWritePos() < wp) ++writeWraps;
        const size_t filled = ring.bufferFilled();
        if(filled == 0) continue;
        const uint32_t rp = ring.getReadPos();
        if(cap - rp < mbs && filled > cap - rp) ++reserveViews;
        const size_t r = readSizes[ri++ % 10];
        if(!readN(std::min(r, filled), "fifo_wrap_stress")) fifoOk = false;
        if(ring.getReadPos() < rp && r) ++readWraps;
        const size_t free = ring.freeSpace();
        if(ring.bufferFilled() + free != cap - 1) invariantOk = false;
        if(ring.writeSpace() > free || (free > 0 && ring.writeSpace() == 0)) wsOk = false;
        if(!fifoOk) break;
    }
    t.check("fifo_order_across_wraps", fifoOk, fmt("consumed=%llu", (unsigned long long)consumedTotal));
    t.check("wraps_observed", readWraps >= 3 && writeWraps >= 3 && reserveViews >= 3,
            fmt("read_wraps=%zu write_wraps=%zu reserve_views=%zu iterations=%zu", readWraps, writeWraps, reserveViews, iterations));
    t.check("filled_plus_free_eq_cap_minus_1", invariantOk);
    t.check("write_space_consistent", wsOk);

    // Explicit: getReadPtr reserve view and bytesWasRead across the end.
    {
        // Drain everything, move pointers so that read_pos = cap - 5.
        readN(ring.bufferFilled(), "drain_all");
        t.check("drain_all_empty", ring.bufferFilled() == 0 && ring.freeSpace() == cap - 1,
                fmt("filled=%zu free=%zu", ring.bufferFilled(), ring.freeSpace()));
        size_t guard = 0;
        while(ring.getReadPos() != cap - 5 && guard++ < 1000000) {
            const uint32_t rp = ring.getReadPos();
            size_t distance = (cap - 5 + cap - rp) % cap;
            size_t n = std::min({distance, ring.writeSpace(), static_cast<size_t>(4096)});
            if(n == 0) n = std::min<size_t>(1, ring.writeSpace());
            writeN(n);
            readN(n, "position_ring");
        }
        t.check("positioned_near_end", ring.getReadPos() == cap - 5, fmt("read_pos=%u", ring.getReadPos()));
        while(ring.bufferFilled() < mbs + 100) writeN(std::min<size_t>(ring.writeSpace(), mbs + 100 - ring.bufferFilled()));
        const uint32_t rpBefore = ring.getReadPos();
        const size_t filledBefore = ring.bufferFilled();
        uint8_t* p = ring.getReadPtr();
        bool viewOk = true;
        for(size_t i = 0; i < mbs; ++i) if(p[i] != patternByte(consumedTotal + i)) { viewOk = false; break; }
        t.check("getReadPtr_reserve_view_1600", viewOk && ring.getReadPos() == rpBefore && ring.bufferFilled() == filledBefore,
                fmt("read_pos=%u contiguous_tail=%zu", rpBefore, cap - rpBefore));
        const uint64_t absBefore = consumedTotal;
        readN(15, "bytesWasRead_across_end");
        t.check("bytesWasRead_across_end", ring.getReadPos() == 10 && consumedTotal == absBefore + 15,
                fmt("read_pos=%u", ring.getReadPos()));
        // Clamp: request more than filled.
        const uint32_t wp = ring.getWritePos();
        const size_t filled = ring.bufferFilled();
        ring.bytesWasRead(filled + 100);
        consumedTotal += filled;
        t.check("bytesWasRead_clamped_to_filled", ring.bufferFilled() == 0 && ring.getReadPos() == wp &&
                ring.freeSpace() == cap - 1, fmt("filled=%zu read_pos=%u write_pos=%u", ring.bufferFilled(), ring.getReadPos(), wp));
    }
    t.check("lock_balance", p1fake::g_lockDepth == 0, fmt("depth=%ld max=%ld calls=%ld", p1fake::g_lockDepth,
            p1fake::g_maxLockDepth, p1fake::g_lockCalls));
    std::printf("SELFTEST capacity=%zu failures=%d provenance_digest=%s\n", cap, t.failures, P1_PROVENANCE_DIGEST);
    return t.failures ? 1 : 0;
}

// ---------------------------------------------------------------------------
// A4 probes.
int windowProbe(const Options& o) {
    static Audio host;
    AudioBuffer ring;
    Options ringOptions = o;
    ringOptions.capacity = "dram";
    setupRing(ring, ringOptions, static_cast<uint16_t>(host.m_frameSizeMP3));
    const size_t n = std::min<size_t>(o.len + 64, ring.writeSpace());
    uint8_t* w = ring.getWritePtr();
    for(size_t i = 0; i < n; ++i) w[i] = patternByte(i);
    ring.bytesWritten(n);
    ExactWindow window(ring.getReadPtr(), o.len);
    std::printf("WINDOW len=%zu reading index=%zu\n", o.len, o.index);
    std::fflush(stdout);
    volatile uint8_t value = window.data[o.index];
    std::printf("WINDOW_READ_OK value=%u\n", static_cast<unsigned>(value));
    return 0;
}

int ringProbe(const Options& o) {
    static Audio host;
    AudioBuffer ring;
    Options ringOptions = o;
    ringOptions.capacity = "dram";
    setupRing(ring, ringOptions, static_cast<uint16_t>(host.m_frameSizeMP3));
    uint8_t* w = ring.getWritePtr();
    for(size_t i = 0; i < o.len; ++i) w[i] = patternByte(i);
    ring.bytesWritten(o.len);
    uint8_t* p = ring.getReadPtr();
    std::printf("RING filled=%zu reading index=%zu\n", ring.bufferFilled(), o.index);
    std::fflush(stdout);
    volatile uint8_t value = p[o.index];
    std::printf("RING_READ_UNDETECTED value=%u (ring memory beyond logical len is readable)\n", static_cast<unsigned>(value));
    return 0;
}

}  // namespace p1

int main(int argc, char** argv) {
    const p1::Options o = p1::parseOptions(argc, argv);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if(o.command == "run") return p1::runCommand(o);
    if(o.command == "buffer-selftest") return p1::bufferSelfTest(o);
    if(o.command == "window-probe") return p1::windowProbe(o);
    if(o.command == "ring-probe") return p1::ringProbe(o);
    p1::usage("command: run | buffer-selftest | window-probe | ring-probe");
}
