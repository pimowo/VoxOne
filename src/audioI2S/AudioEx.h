/*
 * Audio.h
 *
 *  Created on: Oct 28,2018
 *  Updated on: Aug 23,2022
 *      Author: Wolle (schreibfaul1)
 */

#pragma once
#include <atomic>
#include <vector>
#include "../core/radio_url_resolution.h"
#include "../core/flac_bitrate_meter.h"
#include "../core/audio_runtime_config.h"
#include "../core/audio_buffer_metrics.h"
#include "../core/audio_pcm_telemetry.h"
#include "../core/radio_connect_lifetime.h"
#include "../core/radio_reconnect_policy.h"
#include "wav_header_parser.h"
#include "mpeg_ts_aac_parser.h"
#include <Arduino.h>
#include <FS.h>
#include <libb64/cencode.h>
#include <esp32-hal-log.h>

#include <WiFi.h>
#include <WiFiClientSecure.h>
// Suppress the legacy ESP-IDF driver warning around this compatibility include.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcpp"
#include <driver/i2s.h>
#pragma GCC diagnostic pop

#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
#include "hal/gpio_ll.h"
#endif

using namespace std;


extern __attribute__((weak)) void audio_info(const char*);
extern __attribute__((weak)) void audio_id3data(const char*); //ID3 metadata
extern __attribute__((weak)) void audio_id3artist(const char*);
extern __attribute__((weak)) void audio_id3album(const char*);
extern __attribute__((weak)) void audio_id3title(const char*);
extern __attribute__((weak)) void audio_showstreamtitle(const char*);
extern __attribute__((weak)) void audio_showstation(const char*);
extern __attribute__((weak)) void audio_bitrate(const char*);
extern __attribute__((weak)) void audio_commercial(const char*);
extern __attribute__((weak)) void audio_icyurl(const char*);
extern __attribute__((weak)) void audio_icydescription(const char*);
extern __attribute__((weak)) void audio_lasthost(const char*);
extern __attribute__((weak)) void audio_eof_stream(const char*); // The webstream comes to an end
extern __attribute__((weak)) void audio_process_extern(int16_t* buff, uint16_t len, bool *continueI2S); // record audiodata or send via BT
extern __attribute__((weak)) void audio_error(const char*);

#define AUDIO_INFO(...) {char buff[512 + 64]; snprintf(buff, sizeof(buff),__VA_ARGS__); if(audio_info) audio_info(buff);}
#define AUDIO_ERROR(...) {char buff[512 + 64]; snprintf(buff, sizeof(buff),__VA_ARGS__); if(audio_error) audio_error(buff);}
//----------------------------------------------------------------------------------------------------------------------

class AudioBuffer {
// AudioBuffer follows HardwareDescriptor: PSRAM profiles use the large ring;
// non-PSRAM profiles use a bounded DRAM ring.
//
//  m_buffer            m_readPtr                 m_writePtr                 m_endPtr
//   |                       |<------dataLength------->|<------ writeSpace ----->|
//   ▼                       ▼                         ▼                         ▼
//   ---------------------------------------------------------------------------------------------------------------
//   |                     <--m_buffSize-->                                      |      <--m_resBuffSize -->     |
//   ---------------------------------------------------------------------------------------------------------------
//   |<-----freeSpace------->|                         |<------freeSpace-------->|
//
//
//
//   if the space between m_readPtr and buffend < m_resBuffSize copy data from the beginning to resBuff
//   so that the mp3/aac/flac frame is always completed
//
//  m_buffer                      m_writePtr                 m_readPtr        m_endPtr
//   |                                 |<-------writeSpace------>|<--dataLength-->|
//   ▼                                 ▼                         ▼                ▼
//   ---------------------------------------------------------------------------------------------------------------
//   |                        <--m_buffSize-->                                    |      <--m_resBuffSize -->     |
//   ---------------------------------------------------------------------------------------------------------------
//   |<---  ------dataLength--  ------>|<-------freeSpace------->|
//
//

public:
    AudioBuffer(size_t maxBlockSize = 0);       // constructor
    ~AudioBuffer();                             // frees the buffer
    size_t   init();                            // set default values
    bool     isInitialized() { return m_f_init; };
    void     setBufsize(int ram, int psram);
    void     changeMaxBlockSize(uint16_t mbs);  // is default 1600 for mp3 and aac, set 16384 for FLAC
    uint16_t getMaxBlockSize();                 // returns maxBlockSize
    size_t   freeSpace();                       // number of free bytes to overwrite
    size_t   writeSpace();                      // space fom writepointer to bufferend
    size_t   bufferFilled();                    // returns the number of filled bytes
    void     bytesWritten(size_t bw);           // update writepointer
    void     bytesWasRead(size_t br);           // update readpointer
    uint8_t* getWritePtr();                     // returns the current writepointer
    uint8_t* getReadPtr();                      // returns the current readpointer
    uint32_t getWritePos();                     // write position relative to the beginning
    uint32_t getReadPos();                      // read position relative to the beginning
    void     resetBuffer();                     // restore defaults
    bool     havePSRAM() { return m_f_psram; };
    void     lock();
    void     unlock();

protected:
    size_t   m_buffSizePSRAM    =
        voxone::audio_runtime::kPsramInputBufferBytes;
    size_t   m_buffSizeRAM      =
        voxone::audio_runtime::kDramInputBufferBytes;
    size_t   m_buffSize         = 0;
    size_t   m_freeSpace        = 0;
    size_t   m_writeSpace       = 0;
    size_t   m_dataLength       = 0;
    size_t   m_resBuffSizeRAM   =
        voxone::audio_runtime::kCompressedFrameReserveBytes;
    size_t   m_resBuffSizePSRAM =
        voxone::audio_runtime::kFlacFrameReserveBytes;
    size_t   m_resBuffSizeActive =
        voxone::audio_runtime::kCompressedFrameReserveBytes;
    size_t   m_maxBlockSize     = 1600;
    uint8_t* m_buffer           = NULL;
    uint8_t* m_writePtr         = NULL;
    uint8_t* m_readPtr          = NULL;
    uint8_t* m_endPtr           = NULL;
    bool     m_f_start          = true;
    bool     m_f_init           = false;
    bool     m_f_psram          = false;    // PSRAM is available (and used...)
    SemaphoreHandle_t m_mutex   = nullptr;
};
//----------------------------------------------------------------------------------------------------------------------

struct Audio;

class Audio {

    AudioBuffer InBuff; // instance of input buffer

public:
    Audio(bool internalDAC = false, uint8_t channelEnabled = 3,
          uint8_t i2sPort = I2S_NUM_0, bool initializeI2s = true); // #99
    ~Audio();
    bool initializeI2S();
    void setBufsize(int rambuf_sz, int psrambuf_sz);
    bool connecttohost(const char* host, const char* user = "", const char* pwd = "");
    bool connecttoFS(fs::FS& fs, const char* path);
    void setConnectionTimeout(uint16_t timeout_ms, uint16_t timeout_ms_ssl);
    void cancelPendingConnection();
    // Player STOP barrier: stays asserted until its loop-owned cleanup finishes.
    // Unlike cancellation of an active worker, this also covers pre-connect setup.
    void setConnectionStopRequested(bool requested) {
        m_connectionStopRequested.store(requested, std::memory_order_release);
        if (requested) cancelPendingConnection();
    }
    bool connectionStopRequested() const {
        return m_connectionStopRequested.load(std::memory_order_acquire);
    }
    bool setPinout(uint8_t BCLK, uint8_t LRC, uint8_t DOUT, int8_t DIN = I2S_PIN_NO_CHANGE, int8_t MCK = I2S_PIN_NO_CHANGE);
    bool isRunning() {return m_f_running;}
    bool audioStreamStarted() const {return m_f_playing;}
    void armPcmOutput() {
      m_pcmOutputReady.store(false, std::memory_order_release);
      m_pcmOutputArmed.store(true, std::memory_order_release);
    }
    void cancelPcmOutput() {
      m_pcmOutputArmed.store(false, std::memory_order_release);
      m_pcmOutputReady.store(false, std::memory_order_release);
    }
    bool takePcmOutputReady() {
      return m_pcmOutputReady.exchange(false, std::memory_order_acq_rel);
    }
    uint64_t transportProgressBytes() const { return m_transportProgressBytes; }
    // Position is accepted PCM sample frames, not bytes prefetched into InBuff.
    uint64_t pcmPositionSamples() const {
      return static_cast<uint64_t>(m_pcmResumeBaseSamples.load(
                 std::memory_order_acquire)) +
             m_pcmSamplesWritten.load(std::memory_order_acquire);
    }
    uint32_t pcmResumeTargetSamples() const {
      return m_pcmResumeBaseSamples.load(std::memory_order_acquire);
    }
    uint32_t pcmResumeSkippedSamples() const {
      const uint32_t target = pcmResumeTargetSamples();
      const uint32_t remaining = m_pcmResumeRemaining.load(
          std::memory_order_acquire);
      return remaining <= target ? target - remaining : 0;
    }
    void setPcmResumeTarget(uint32_t samples, uint32_t sampleRate) {
      m_pcmResumeBaseSamples.store(samples, std::memory_order_release);
      m_pcmResumeRemaining.store(samples, std::memory_order_release);
      m_pcmResumeRate = sampleRate;
    }
    uint8_t takePcmResumeFailure() {
      return m_pcmResumeFailure.exchange(0, std::memory_order_acq_rel);
    }
    bool transportConnected() const {
      return m_localFileActive ? !m_webFileDataComplete
                               : (_client && _client->connected());
    }
    bool transportBodyComplete() const {
      return m_streamType == ST_WEBFILE && m_webFileDataComplete;
    }
    uint32_t transportBufferedBytes() { return InBuff.bufferFilled(); }
    bool transportBufferedFrameAvailable() {
      return InBuff.bufferFilled() >= InBuff.getMaxBlockSize();
    }
    bool startAudioTask();
    void stopAudioTask();
    bool audioTaskRunning() const { return m_audioTaskRunning; }
    void setTransportPaused(bool paused) {
      m_transportPaused.store(paused, std::memory_order_release);
    }
    void loop();
    void serviceDeferredCleanup();
    uint32_t stopSong();
    void forceMono(bool m);
    void setBalance(int8_t bal = 0);
    void setVolume(uint8_t vol);
    uint32_t getSampleRate();
    uint32_t decodedSampleRate() const {
      return m_decodedSampleRate.load(std::memory_order_acquire);
    }
    AudioPcmTelemetry pcmTelemetry() const {
      return {
          static_cast<DecodedAudioCodec>(
              m_decodedCodec.load(std::memory_order_acquire)),
          m_decodedBitRate.load(std::memory_order_acquire),
          m_decodedSampleRate.load(std::memory_order_acquire),
          m_pcmFramesWritten.load(std::memory_order_acquire),
          m_pcmBytesWritten.load(std::memory_order_acquire)};
    }
    uint32_t audioTaskStackHighWaterMark() const {
      return m_audioTaskStackHwm.load(std::memory_order_acquire);
    }
    uint32_t connectTaskStackHighWaterMark() const {
      return m_connectTaskStackHwm.load(std::memory_order_acquire);
    }
    uint8_t  getBitsPerSample();
    uint8_t  getChannels();
    uint32_t getBitRate(bool avg = false);

    void setDefaults();
    uint16_t get_VUlevel(uint16_t dimension);
    
    bool     eofHeader;
    uint32_t inBufferFilled(); // returns the number of stored bytes in the inputbuffer
    void setTone(int8_t gainLowPass, int8_t gainBandPass, int8_t gainHighPass);
private:

    #ifndef ESP_ARDUINO_VERSION_VAL
        #define ESP_ARDUINO_VERSION_MAJOR 0
        #define ESP_ARDUINO_VERSION_MINOR 0
        #define ESP_ARDUINO_VERSION_PATCH 0
    #endif

    bool latinToUTF8(char* buff, size_t bufflen);
    //void setDefaults(); // free buffers and set defaults
    void initInBuff();
    bool closeLocalFile(uint32_t timeoutMs);
    bool httpPrint(const char* host);
    bool connectToHost(const char* host, const char* user, const char* pwd,
                       bool startResolution);
    bool followResolutionUrl(const char* host, const char* source);
    bool resolutionError(const char* reason);
    void processWebStream();
    void processWebFile();
    void processWebStreamTS(bool monitorTransport);
    void processWebStreamHLS(bool monitorTransport);
    void playAudioData();
    void requestAudioDecode();
    void performAudioTask();
    static void audioTaskEntry(void* context);
    void audioTaskLoop();
    void resetAudioBufferStats();
    bool tuneAudioSocket(WiFiClient& client);
    bool readPlayListData();
    const char* parsePlaylist_M3U();
    const char* parsePlaylist_PLS();
    const char* parsePlaylist_ASX();
    const char* parsePlaylist_M3U8();
    bool STfromEXTINF(char* str);
    void showCodecParams();
    int  findNextSync(uint8_t* data, size_t len);
    int  sendBytes(uint8_t* data, size_t len);
    void updateBitrate();
    void printDecodeError(int r);
    void showID3Tag(const char* tag, const char* val);
    void unicode2utf8(char* buff, uint32_t len);
    size_t readAudioHeader(uint32_t bytes);
    int  read_WAV_Header(uint8_t* data, size_t len);
    int  read_FLAC_Header(uint8_t *data, size_t len);
    int  read_ID3_Header(uint8_t* data, size_t len);
    int  read_M4A_Header(uint8_t* data, size_t len);
    size_t process_m3u8_ID3_Header(uint8_t* packet);
    bool setSampleRate(uint32_t hz);
    bool setBitsPerSample(int bits);
    bool setChannels(int channels);
    bool setBitrate(int br);
    bool playChunk();
    bool playSample(int16_t sample[2]) ;
    void playI2Sremains();
    int32_t Gain(int16_t s[2]);
    bool fill_InputBuf();
    void showstreamtitle(const char* ml);
    bool parseContentType(char* ct);
    bool parseHttpResponseHeader();
    bool initializeDecoder();
    void urlencode(char* buff, uint16_t buffLen, bool spacesOnly = false);
    int16_t* IIR_filterChain0(int16_t iir_in[2], bool clear = false);
    int16_t* IIR_filterChain1(int16_t* iir_in, bool clear = false);
    int16_t* IIR_filterChain2(int16_t* iir_in, bool clear = false);
    inline void setDatamode(uint8_t dm){m_datamode=dm;}
    inline uint8_t getDatamode(){return m_datamode;}
    void IIR_calculateCoefficients(int8_t G1, int8_t G2, int8_t G3, uint32_t sampleRate);
    void applyPendingAudioParameters(); // PCM block boundary, under I2S output guard
    void _computeVUlevel(int16_t sample[2]);
    static void connectTask(void* pvParams);

    //+++ W E B S T R E A M  -  H E L P   F U N C T I O N S +++
    uint16_t readMetadata(uint16_t b, bool first = false);
    size_t   chunkedDataTransfer(uint8_t* bytes);
    bool     readID3V1Tag();
    void     slowStreamDetection(uint32_t inBuffFilled, uint32_t maxFrameSize);
    int      readClient();
    int      readClient(uint8_t* buffer, size_t length);
    size_t   readClientBytes(char* buffer, size_t length);

    //++++ implement several function with respect to the index of string ++++
    void trim(char *s) {
    //fb   trim in place
        char *pe;
        char *p = s;
        while ( isspace(*p) ) p++; //left
        pe = p; //right
        while ( *pe != '\0' ) pe++;
        do {
            pe--;
        } while ( (pe > p) && isspace(*pe) );
        if (p == s) {
            *++pe = '\0';
        } else {  //move
            while ( p <= pe ) *s++ = *p++;
            *s = '\0';
        }
    }

    bool startsWith (const char* base, const char* str) {
    //fb
        char c;
        while ( (c = *str++) != '\0' )
          if (c != *base++) return false;
        return true;
    }

    bool endsWith (const char* base, const char* str) {
    //fb
        int slen = strlen(str) - 1;
        const char *p = base + strlen(base) - 1;
        while(p > base && isspace(*p)) p--;  // rtrim
        p -= slen;
        if (p < base) return false;
        return (strncmp(p, str, slen) == 0);
    }

    int indexOf (const char* base, const char* str, int startIndex = 0) {
    //fb
        const char *p = base;
        for (; startIndex > 0; startIndex--)
            if (*p++ == '\0') return -1;
        char* pos = strstr(p, str);
        if (pos == nullptr) return -1;
        return pos - base;
    }

    int indexOf (const char* base, char ch, int startIndex = 0) {
    //fb
        const char *p = base;
        for (; startIndex > 0; startIndex--)
            if (*p++ == '\0') return -1;
        char *pos = strchr(p, ch);
        if (pos == nullptr) return -1;
        return pos - base;
    }

    int lastIndexOf(const char* haystack, const char* needle) {
    //fb
        int nlen = strlen(needle);
        if (nlen == 0) return -1;
        const char *p = haystack - nlen + strlen(haystack);
        while (p >= haystack) {
          int i = 0;
          while (needle[i] == p[i])
            if (++i == nlen) return p - haystack;
          p--;
        }
        return -1;
    }

    int lastIndexOf(const char* haystack, const char needle) {
    //fb
        const char *p = strrchr(haystack, needle);
        return (p ? p - haystack : -1);
    }

    int specialIndexOf (uint8_t* base, const char* str, int baselen, bool exact = false){
        int result;  // seek for str in buffer or in header up to baselen, not nullterninated
        if (strlen(str) > baselen) return -1; // if exact == true seekstr in buffer must have "\0" at the end
        for (int i = 0; i < baselen - strlen(str); i++){
            result = i;
            for (int j = 0; j < strlen(str) + exact; j++){
                if (*(base + i + j) != *(str + j)){
                    result = -1;
                    break;
                }
            }
            if (result >= 0) break;
        }
        return result;
    }

    // some other functions
    size_t bigEndian(uint8_t* base, uint8_t numBytes, uint8_t shiftLeft = 8){
        size_t result = 0;
        if(numBytes < 1 or numBytes > 4) return 0;
        for (int i = 0; i < numBytes; i++) {
                result += *(base + i) << (numBytes -i - 1) * shiftLeft;
        }
        return result;
    }
    bool b64encode(const char* source, uint16_t sourceLength, char* dest){
        size_t size = base64_encode_expected_len(sourceLength) + 1;
        char * buffer = (char *) malloc(size);
        if(buffer) {
            base64_encodestate _state;
            base64_init_encodestate(&_state);
            int len = base64_encode_block(&source[0], sourceLength, &buffer[0], &_state);
            len = base64_encode_blockend((buffer + len), &_state);
            memcpy(dest, buffer, strlen(buffer));
            dest[strlen(buffer)] = '\0';
            free(buffer);
            return true;
        }
        return false;
    }
    void vector_clear_and_shrink(vector<char*>&vec){
        uint size = vec.size();
        for (int i = 0; i < size; i++) {
            if(vec[i]){
                free(vec[i]);
                vec[i] = NULL;
            }
        }
        vec.clear();
        vec.shrink_to_fit();
    }
    uint32_t simpleHash(const char* str){
        if(str == NULL) return 0;
        uint32_t hash = 0;
        for(int i=0; i<strlen(str); i++){
        if(str[i] < 32) continue; // ignore control sign
        hash += (str[i] - 31) * i * 32;
        }
        return hash;
  }

private:
    enum : int { APLL_AUTO = -1, APLL_ENABLE = 1, APLL_DISABLE = 0 };
    enum : int { EXTERNAL_I2S = 0, INTERNAL_DAC = 1, INTERNAL_PDM = 2 };
    enum : int { FORMAT_NONE = 0, FORMAT_M3U = 1, FORMAT_PLS = 2, FORMAT_ASX = 3, FORMAT_M3U8 = 4};
    enum : int { AUDIO_NONE, HTTP_RESPONSE_HEADER, AUDIO_DATA,
                 AUDIO_PLAYLISTINIT, AUDIO_PLAYLISTHEADER,  AUDIO_PLAYLISTDATA};
    enum : int { FLAC_BEGIN = 0, FLAC_MAGIC = 1, FLAC_MBH =2, FLAC_SINFO = 3, FLAC_PADDING = 4, FLAC_APP = 5,
                 FLAC_SEEK = 6, FLAC_VORBIS = 7, FLAC_CUESHEET = 8, FLAC_PICTURE = 9, FLAC_OKAY = 100};
    enum : int { M4A_BEGIN = 0, M4A_FTYP = 1, M4A_CHK = 2, M4A_MOOV = 3, M4A_FREE = 4, M4A_TRAK = 5, M4A_MDAT = 6,
                 M4A_ILST = 7, M4A_MP4A = 8, M4A_AMRDY = 99, M4A_OKAY = 100};
    enum : int { CODEC_NONE = 0, CODEC_WAV = 1, CODEC_MP3 = 2, CODEC_AAC = 3, CODEC_M4A = 4, CODEC_FLAC = 5,
                 CODEC_OGG = 6};
    enum : int { ST_NONE = 0, ST_WEBFILE = 1, ST_WEBSTREAM = 2};
    enum ChunkedState : uint8_t {
        CHUNK_SIZE,
        CHUNK_EXTENSION,
        CHUNK_SIZE_LF,
        CHUNK_PAYLOAD,
        CHUNK_PAYLOAD_CR,
        CHUNK_PAYLOAD_LF,
        CHUNK_TRAILER_START,
        CHUNK_TRAILER,
        CHUNK_TRAILER_LF,
        CHUNK_TRAILER_FINAL_LF,
        CHUNK_DONE,
        CHUNK_ERROR
    };
    typedef enum { LEFTCHANNEL=0, RIGHTCHANNEL=1 } SampleIndex;
    typedef enum { LOWSHELF = 0, PEAKEQ = 1, HIFGSHELF =2 } FilterType;

    typedef struct _filter{
        float a0;
        float a1;
        float a2;
        float b1;
        float b2;
    } filter_t;

    WiFiClient            client;       // @suppress("Abstract class cannot be instantiated")
    WiFiClientSecure      clientsecure; // @suppress("Abstract class cannot be instantiated")
    WiFiClient*           _client = nullptr;
    File                  m_localFile;
    bool                  m_localFileUsesSd = false;
    bool                  m_localFileClosePending = false;
    int                   m_tunedSocketFd = -1;
    TaskHandle_t          m_audioTaskHandle = nullptr;
    SemaphoreHandle_t     m_audioTaskMutex = nullptr;
    volatile bool         m_audioTaskRunning = false;
    volatile bool         m_audioDecodeReady = false;
    i2s_config_t          m_i2s_config = {}; // stores values for I2S driver
    i2s_pin_config_t      m_pin_config = {};
    std::vector<char*>    m_playlistContent; // m3u8 playlist buffer
    std::vector<char*>    m_playlistURL;     // m3u8 streamURLs buffer
    std::vector<uint32_t> m_hashQueue;
    voxone::radio::UrlHopBudget m_urlHopBudget;
    
    struct ConnectParams {
      char *hostwoext = nullptr;
      uint16_t port = 80;
      uint16_t timeoutMs = 0;
      WiFiClient* client = nullptr;
      Audio* instance = nullptr;
      
      ConnectParams(char* h, uint16_t p, uint16_t timeout, WiFiClient* c,
                    Audio* a)
        : hostwoext(h), port(p), timeoutMs(timeout), client(c), instance(a) {}
    };
    voxone::radio::ConnectAttemptLifetime m_connectAttempt;
    std::atomic<bool> m_connectionStopRequested{false};
    voxone::radio::SegmentTransportWatchdog m_segmentTransportWatchdog;
    voxone::audio::MpegTsAacParser m_tsParser;
    voxone::audio::TsStreamRecoveryPolicy m_tsRecoveryPolicy;
    
    const size_t    m_frameSizeWav  = 1024 * 8;
    const size_t    m_frameSizeMP3  = 1600;
    const size_t    m_frameSizeAAC  = 1600;
    const size_t    m_frameSizeFLAC =
        voxone::audio_runtime::kFlacFrameReserveBytes;

    char            chbuf[512 + 128];               // must be greater than m_lastHost #254
    char            m_lastHost[512];                // Store the last URL to a webstream
    char*           m_playlistBuff = NULL;          // stores playlistdata
    filter_t        m_filter[3];                    // digital filters
    std::atomic<uint32_t> m_sampleRate{16000};
    std::atomic<uint32_t> m_decodedSampleRate{0};   // published only after decoded PCM
    std::atomic<uint32_t> m_decodedBitRate{0};      // same decoded PCM boundary
    std::atomic<uint32_t> m_pcmFramesWritten{0};    // complete decoder frames sent to I2S
    std::atomic<uint32_t> m_pcmBytesWritten{0};     // accepted I2S DMA bytes, wraps after ~6 h
    std::atomic<uint32_t> m_pcmResumeBaseSamples{0};
    std::atomic<uint32_t> m_pcmSamplesWritten{0};
    std::atomic<uint32_t> m_pcmResumeRemaining{0};  // decoded samples to discard
    uint32_t m_pcmResumeRate = 0;
    std::atomic<uint8_t> m_pcmResumeFailure{0};
    std::atomic<uint32_t> m_audioTaskStackHwm{0};
    std::atomic<uint32_t> m_connectTaskStackHwm{0};
    std::atomic<uint8_t> m_decodedCodec{
        static_cast<uint8_t>(DecodedAudioCodec::None)};
    uint32_t        m_bitRate=0;                    // current bitrate given fom decoder
    uint32_t        m_avr_bitrate = 0;              // average bitrate, median computed by VBR
    voxone::audio::FlacBitrateMeter m_flacBitrateMeter;
    uint32_t        m_metacount = 0;                // counts down bytes between metadata
    int             m_controlCounter = 0;           // Status within readID3data() and readWaveHeader()
    std::atomic<int8_t> m_requestedBalance{0};
    int8_t          m_balance = 0;                  // PCM consumer-owned block snapshot
    std::atomic<uint8_t> m_vol{64};                 // cross-task volume
    uint8_t         m_bitsPerSample = 16;           // bitsPerSample
    uint8_t         m_channels = 2;
    uint8_t         m_i2s_num = I2S_NUM_0;          // I2S_NUM_0 or I2S_NUM_1
    uint8_t         m_playlistFormat = 0;           // M3U, PLS, ASX
    uint8_t         m_codec = CODEC_NONE;           //
    uint8_t         m_expectedCodec = CODEC_NONE;   // set in connecttohost (e.g. http://url.mp3 -> CODEC_MP3)
    uint8_t         m_expectedPlsFmt = FORMAT_NONE; // set in connecttohost (e.g. streaming01.m3u) -> FORMAT_M3U)
    uint8_t         m_streamType = ST_NONE;
    uint8_t         m_ID3Size = 0;                  // lengt of ID3frame - ID3header
    int16_t         m_outBuff[2048*2];              // Interleaved L/R
    int16_t         m_validSamples = 0;
    int16_t         m_curSample = 0;
    uint16_t        m_datamode = 0;                 // Statemaschine
    uint16_t        m_streamTitleHash = 0;          // remember streamtitle, ignore multiple occurence in metadata
    uint16_t        m_timeout_ms = 250;
    uint16_t        m_timeout_ms_ssl = 2700;
    uint8_t         m_flacBitsPerSample = 0;        // bps should be 16
    uint8_t         m_flacNumChannels = 0;          // can be read out in the FLAC file header
    uint32_t        m_flacSampleRate = 0;           // can be read out in the FLAC file header
    uint32_t        m_flacMaxFrameSize = 0;         // 24-bit value from the FLAC STREAMINFO header
    uint16_t        m_flacMaxBlockSize = 0;         // can be read out in the FLAC file header
    uint32_t        m_flacTotalSamplesInStream = 0; // can be read out in the FLAC file header
    uint32_t        m_metaint = 0;                  // Number of databytes between metadata
    uint32_t        m_chunkcount = 0 ;              // Counter for chunked transfer
    uint16_t        m_chunkLineLength = 0;          // Bounded size/extension/trailer line length
    ChunkedState    m_chunkState = CHUNK_SIZE;
    bool            m_chunkHasDigits = false;
    uint32_t        m_t0 = 0;                       // store millis(), is needed for a small delay
    uint32_t        m_contentlength = 0;            // Stores the length if the stream comes from fileserver
    uint32_t        m_bytesNotDecoded = 0;          // pictures or something else that comes with the stream
    voxone::audio::AudioBufferMetrics m_audioBufferMetrics;
    uint64_t        m_transportProgressBytes = 0;   // bytes consumed from the active HTTP transport
    uint16_t        m_m3u8_targetDuration = 10;     //
    bool            m_f_metadata = false;           // assume stream without metadata
    bool            m_f_exthdr = false;             // ID3 extended header
    bool            m_f_ssl = false;
    bool            m_f_running = false;
    bool            m_f_firstCall = false;          // InitSequence for web stream processing
    bool            m_webFileDataComplete = false;  // HTTP body complete; decoder may still be draining
    bool            m_localFileActive = false;
    bool            m_f_chunked = false ;           // Station provides chunked transfer
    bool            m_f_contentLength = false;      // HTTP response declared Content-Length
    bool            m_f_connectionClose = false;    // active response cannot be reused
    bool            m_f_playing = false;            // valid mp3 stream recognized
    std::atomic<bool> m_pcmOutputArmed{false};       // wait for the first decoded PCM frame
    std::atomic<bool> m_pcmOutputReady{false};       // first frame reached I2S while DAC was muted
    std::atomic<bool> m_transportPaused{false};
    bool            m_f_forceMono = false;          // if true stereo -> mono
    bool            m_f_internalDAC = false;        // false: output vis I2S, true output via internal DAC
    bool            m_f_i2sInstalled = false;
    bool            m_f_m3u8data = false;           // used in processM3U8entries
    bool            m_f_Log = false;                // set in platformio.ini  -DAUDIO_LOG and -DCORE_DEBUG_LEVEL=3 or 4
    bool            m_f_continue = false;           // next m3u8 chunk is available
    bool            m_f_ts = true;                  // transport stream
    uint8_t         m_f_channelEnabled = 3;         // internal DAC, both channels
    uint32_t        m_audioDataStart = 0;           // in bytes
    size_t          m_audioDataSize = 0;            //
    voxone::audio::WavHeaderParser m_wavHeaderParser;
    float           m_filterBuff[3][2][2][2];       // IIR filters memory for Audio DSP
    size_t          m_i2s_bytesWritten = 0;         // set in i2s_write() but not used
    // One lock-free publication for all three controls (offset binary bytes).
    // Rapid updates coalesce to the latest complete value at the next block.
    static_assert(ATOMIC_INT_LOCK_FREE == 2 && ATOMIC_CHAR_LOCK_FREE == 2,
                  "Audio parameter publication must be lock-free");
    std::atomic<uint32_t> m_requestedTone{0x808080};
    uint32_t        m_appliedTone = 0x808080;
    uint32_t        m_filterSampleRate = 0;

    uint16_t  vuLeft, vuRight;
};

//----------------------------------------------------------------------------------------------------------------------
