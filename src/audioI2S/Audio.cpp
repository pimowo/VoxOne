#include "../core/options.h"
/*
 * Audio.cpp
 *
 *  Created on: Oct 26.2018
 *
 *  Version 2.0.5k
 *  Updated on: Aug 23.2022
 *      Author: Wolle (schreibfaul1)
 *
 */
#include "AudioEx.h"
#include "mp3_decoder/mp3_decoder.h"
#include "../core/pcm_resume.h"
#include "aac_decoder/aac_decoder.h"
#include "flac_decoder/flac_decoder.h"
#include "../core/config.h"
#include "../core/audio_balance.h"
#include "../core/local_pcm_vu_policy.h"
#include "../core/audio_visual_core.h"
#include "../core/radio_format_detection.h"
#include "../core/radio_http_request.h"
#include "../core/radio_reconnect_policy.h"
#include "../core/radio_url_request_parts.h"
#include "../core/system_operation_state.h"
#include "../core/version.h"
#include "web_file_bounds.h"
#include "audio_ring_math.h"
#include "local_file_read_policy.h"
#include "../core/i2s_output_lock.h"
#include "../core/sd_card.h"
#include <new>
#include <lwip/sockets.h>
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE && VOXONE_BT_I2S_RX_ENABLED
#include "../core/source_manager.h"
static inline bool radioCanUseI2S() { return radioI2SOutputEnabled(); }
#else
static inline bool radioCanUseI2S() { return !systemUpdateAudioBlocked(); }
#endif

namespace {

bool audioPsramInit() {
    return voxone::hardware::hardwareCapabilities().supportsPsram &&
           psramInit();
}

bool audioPsramFound() {
    return voxone::hardware::hardwareCapabilities().supportsPsram &&
           psramFound();
}

constexpr TickType_t kI2SOutputLockWait = pdMS_TO_TICKS(100);
constexpr uint32_t kSdFileCloseTimeoutMs = 2000;
constexpr char kVoxOneUserAgentHeader[] =
    "User-Agent: VoxOne/" VOXONE_VERSION "\r\n";

class SdFileIoGuard {
 public:
    explicit SdFileIoGuard(bool required, uint32_t timeoutMs = 750)
        : required_(required),
          locked_(!required || voxone::sd_card::lockFileIo(timeoutMs)) {}
    ~SdFileIoGuard() {
        if(required_ && locked_) voxone::sd_card::unlockFileIo();
    }
    explicit operator bool() const { return locked_; }

 private:
    bool required_;
    bool locked_;
};

}  // namespace

#ifndef DMA_BUFCOUNT
  #define DMA_BUFCOUNT  8
#endif
#ifndef DMA_BUFLEN
  #define DMA_BUFLEN  512   //  (512)
#endif
#ifdef ESP_ARDUINO_3
#define dma_buf_count dma_desc_num
#define dma_buf_len dma_frame_num
#endif
//---------------------------------------------------------------------------------------------------------------------
AudioBuffer::AudioBuffer(size_t maxBlockSize) {
    m_mutex = xSemaphoreCreateRecursiveMutex();
    // if maxBlockSize isn't set use defaultspace (1600 bytes) is enough for aac and mp3 player
    if(maxBlockSize) m_resBuffSizeRAM  = maxBlockSize;
    if(maxBlockSize) m_maxBlockSize = maxBlockSize;
}

AudioBuffer::~AudioBuffer() {
    lock();
    if(m_buffer)
        free(m_buffer);
    m_buffer = NULL;
    unlock();
    if(m_mutex) vSemaphoreDelete(m_mutex);
    m_mutex = nullptr;
}

void AudioBuffer::lock() {
    if(m_mutex) xSemaphoreTakeRecursive(m_mutex, portMAX_DELAY);
}

void AudioBuffer::unlock() {
    if(m_mutex) xSemaphoreGiveRecursive(m_mutex);
}

void AudioBuffer::setBufsize(int ram, int psram) {
    lock();
    if (ram > -1) // -1 == default / no change
        m_buffSizeRAM = ram;
    if (psram > -1)
        m_buffSizePSRAM = psram;
    unlock();
}

size_t AudioBuffer::init() {
    lock();
    if(m_buffer) free(m_buffer);
    m_buffer = NULL;
    m_f_init = false;
    m_f_psram = false;
    m_resBuffSizeActive = m_resBuffSizeRAM;
    const size_t psramAllocation = m_buffSizePSRAM + m_resBuffSizePSRAM;
    const auto plan = voxone::audio_runtime::currentInputBufferPlan();
    if(plan.usePsram && audioPsramInit() && m_buffSizePSRAM > 0) {
        // Allocate the 512 KiB ring and the complete FLAC frame reserve in PSRAM.
        m_buffSize = m_buffSizePSRAM;
        m_buffer = (uint8_t*) ps_calloc(psramAllocation, sizeof(uint8_t));
        m_f_psram = m_buffer != nullptr;
        if(m_buffer) m_resBuffSizeActive = m_resBuffSizePSRAM;
    }
    if(m_buffer == NULL) {
        // A missing/failed PSRAM path falls back directly to the bounded DRAM
        // profile; never request the 512 KiB ring from internal heap.
        m_f_psram = false;
        m_buffSize = m_buffSizeRAM;
        m_buffer = (uint8_t*) calloc(m_buffSizeRAM + m_resBuffSizeRAM,
                                     sizeof(uint8_t));
        if(m_buffer) m_resBuffSizeActive = m_resBuffSizeRAM;
    }
    if(!m_buffer) {
        unlock();
        return 0;
    }
    m_f_init = true;
    resetBuffer();
    const size_t result = m_buffSize;
    unlock();
    return result;
}

void AudioBuffer::changeMaxBlockSize(uint16_t mbs){
    lock();
    m_maxBlockSize = min(static_cast<size_t>(mbs), m_resBuffSizeActive);
    unlock();
    return;
}

uint16_t AudioBuffer::getMaxBlockSize(){
    lock();
    const uint16_t result = m_maxBlockSize;
    unlock();
    return result;
}

size_t AudioBuffer::freeSpace() {
    lock();
    if(!m_buffer || !m_readPtr || !m_writePtr || m_buffSize < 2) {
        unlock();
        return 0;
    }
    const auto ringSpace = voxone::audio_ring::space(
        m_buffSize, static_cast<size_t>(m_readPtr - m_buffer),
        static_cast<size_t>(m_writePtr - m_buffer), m_f_start);
    m_freeSpace = ringSpace.freeBytes;
    const size_t result = m_freeSpace;
    unlock();
    return result;
}

size_t AudioBuffer::writeSpace() {
    lock();
    if(!m_buffer || !m_readPtr || !m_writePtr || m_buffSize < 2) {
        unlock();
        return 0;
    }
    const auto ringSpace = voxone::audio_ring::space(
        m_buffSize, static_cast<size_t>(m_readPtr - m_buffer),
        static_cast<size_t>(m_writePtr - m_buffer), m_f_start);
    m_writeSpace = ringSpace.contiguousWriteBytes;
    const size_t result = m_writeSpace;
    unlock();
    return result;
}

size_t AudioBuffer::bufferFilled() {
    lock();
    if(m_writePtr >= m_readPtr) {
        m_dataLength = (m_writePtr - m_readPtr);
    } else {
        m_dataLength = (m_endPtr - m_readPtr) + (m_writePtr - m_buffer);
    }
    const size_t result = m_dataLength;
    unlock();
    return result;
}

void AudioBuffer::bytesWritten(size_t bw) {
    lock();
    if(!m_buffer || !m_writePtr || m_buffSize == 0) {
        unlock();
        return;
    }
    const size_t writable = writeSpace();
    if(bw > writable) {
        log_e("AudioBuffer write advance %u exceeds contiguous space %u",
              static_cast<unsigned>(bw), static_cast<unsigned>(writable));
        bw = writable;
    }
    const size_t position = static_cast<size_t>(m_writePtr - m_buffer);
    m_writePtr = m_buffer +
        voxone::audio_ring::advance(m_buffSize, position, bw);
    if(bw && m_f_start)
        m_f_start = false;
    unlock();
}

void AudioBuffer::bytesWasRead(size_t br) {
    lock();
    if(!m_buffer || !m_readPtr || m_buffSize == 0) {
        unlock();
        return;
    }
    const size_t filled = bufferFilled();
    if(br > filled) br = filled;
    const size_t position = static_cast<size_t>(m_readPtr - m_buffer);
    m_readPtr = m_buffer +
        voxone::audio_ring::advance(m_buffSize, position, br);
    if(m_readPtr == m_writePtr) m_f_start = true;
    unlock();
}

uint8_t* AudioBuffer::getWritePtr() {
    lock();
    uint8_t* result = m_writePtr;
    unlock();
    return result;
}

uint8_t* AudioBuffer::getReadPtr() {
    lock();
    size_t len = m_endPtr - m_readPtr;
    if(len < m_maxBlockSize) { // be sure the last frame is completed
        memcpy(m_endPtr, m_buffer, m_maxBlockSize - len);  // cpy from m_buffer to m_endPtr with len
    }
    uint8_t* result = m_readPtr;
    unlock();
    return result;
}

void AudioBuffer::resetBuffer() {
    lock();
    m_writePtr = m_buffer;
    m_readPtr = m_buffer;
    m_endPtr = m_buffer + m_buffSize;
    m_f_start = true;
    // memset(m_buffer, 0, m_buffSize); //Clear Inputbuffer
    unlock();
}

uint32_t AudioBuffer::getWritePos() {
    lock();
    const uint32_t result = m_writePtr - m_buffer;
    unlock();
    return result;
}

uint32_t AudioBuffer::getReadPos() {
    lock();
    const uint32_t result = m_readPtr - m_buffer;
    unlock();
    return result;
}
//---------------------------------------------------------------------------------------------------------------------
Audio::Audio(bool internalDAC /* = false */,
             uint8_t channelEnabled /* = I2S_DAC_CHANNEL_BOTH_EN */,
             uint8_t i2sPort, bool initializeI2s) {

    m_audioTaskMutex = xSemaphoreCreateRecursiveMutex();
    if(!voxone::i2s_output::begin())
        log_e("shared I2S0 output mutex creation failed");

    //    build-in-DAC works only with ESP32 (ESP32-S3 has no build-in-DAC)
    //    build-in-DAC last working Arduino Version: 2.0.0-RC2
    //    possible values for channelEnabled are:
    //    I2S_DAC_CHANNEL_DISABLE  = 0,     Disable I2S built-in DAC signals
    //    I2S_DAC_CHANNEL_RIGHT_EN = 1,     Enable I2S built-in DAC right channel, maps to DAC channel 1 on GPIO25
    //    I2S_DAC_CHANNEL_LEFT_EN  = 2,     Enable I2S built-in DAC left  channel, maps to DAC channel 2 on GPIO26
    //    I2S_DAC_CHANNEL_BOTH_EN  = 0x3,   Enable both of the I2S built-in DAC channels.
    //    I2S_DAC_CHANNEL_MAX      = 0x4,   I2S built-in DAC mode max index
#ifdef AUDIO_LOG
    m_f_Log = true;
#endif
    clientsecure.setInsecure();  // if that can't be resolved update to ESP32 Arduino version 1.0.5-rc05 or higher
    m_f_channelEnabled = channelEnabled;
    m_f_internalDAC = internalDAC;
    //i2s configuration
    m_i2s_num = i2sPort; // i2s port number
    m_i2s_config.sample_rate          = 16000;
    m_i2s_config.bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT;
    m_i2s_config.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;
    m_i2s_config.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1; // interrupt priority
#ifdef OLD_DMABUF_PARAMS
    m_i2s_config.dma_buf_count        = 16;    // 4×512×16=32768
#else
    const bool psramReady             = audioPsramInit();
    m_i2s_config.dma_buf_count        = psramReady ? 16 : DMA_BUFCOUNT;
#endif
    m_i2s_config.dma_buf_len          =
#ifdef OLD_DMABUF_PARAMS
        audioPsramInit() ? 512 : DMA_BUFLEN;
#else
        psramReady ? 512 : DMA_BUFLEN;
#endif
    m_i2s_config.use_apll             = APLL_DISABLE; // must be disabled in V2.0.1-RC1
    m_i2s_config.tx_desc_auto_clear   = true;   // new in V1.0.1
    m_i2s_config.fixed_mclk           = I2S_PIN_NO_CHANGE;


    if (internalDAC)  {

        #ifdef CONFIG_IDF_TARGET_ESP32  // ESP32S3 has no DAC

            log_i("internal DAC");
            m_i2s_config.mode             = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN );

            #if ESP_ARDUINO_VERSION_MAJOR >= 2
                m_i2s_config.communication_format = (i2s_comm_format_t)(I2S_COMM_FORMAT_STAND_MSB); // vers >= 2.0.0
            #else
                m_i2s_config.communication_format = (i2s_comm_format_t)(I2S_COMM_FORMAT_I2S_MSB);
            #endif

            if(m_f_channelEnabled != I2S_DAC_CHANNEL_BOTH_EN) {
                m_f_forceMono = true;
            }

        #endif

    }
    else {
        m_i2s_config.mode             = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);

        #if ESP_ARDUINO_VERSION_MAJOR >= 2
            m_i2s_config.communication_format = (i2s_comm_format_t)(I2S_COMM_FORMAT_STAND_I2S); // Arduino vers. > 2.0.0
        #else
            m_i2s_config.communication_format = (i2s_comm_format_t)(I2S_COMM_FORMAT_I2S | I2S_COMM_FORMAT_I2S_MSB);
        #endif

        m_f_forceMono = false;
    }

    if (initializeI2s) initializeI2S();

    for(int i = 0; i <3; i++) {
        m_filter[i].a0  = 1;
        m_filter[i].a1  = 0;
        m_filter[i].a2  = 0;
        m_filter[i].b1  = 0;
        m_filter[i].b2  = 0;
    }
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::initializeI2S() {
    if (m_f_i2sInstalled) return true;
#if !defined(CONFIG_IDF_TARGET_ESP32)
    if (m_f_internalDAC) return false;
#endif
    voxone::i2s_output::Guard outputGuard(kI2SOutputLockWait);
    if(!outputGuard) return false;
    if (i2s_driver_install((i2s_port_t)m_i2s_num, &m_i2s_config, 0, NULL) != ESP_OK)
        return false;
#ifdef CONFIG_IDF_TARGET_ESP32
    if (m_f_internalDAC)
        i2s_set_dac_mode((i2s_dac_mode_t)m_f_channelEnabled);
#endif
    m_f_i2sInstalled = true;
    i2s_zero_dma_buffer((i2s_port_t)m_i2s_num);
    return true;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::setBufsize(int rambuf_sz, int psrambuf_sz) {
    if(InBuff.isInitialized()) {
        log_e("Audio::setBufsize must not be called after audio is initialized");
        return;
    }
    InBuff.setBufsize(rambuf_sz, psrambuf_sz);
};

void Audio::initInBuff() {
    if(!InBuff.isInitialized()) {
        size_t size = InBuff.init();
        if (size > 0) {
            AUDIO_INFO("PSRAM %sfound, inputBufferSize: %u bytes", InBuff.havePSRAM()?"":"not ", size - 1);
        }
    }
    InBuff.changeMaxBlockSize(1600); // default size mp3 or aac
}

bool Audio::startAudioTask() {
    if(m_audioTaskRunning || m_audioTaskHandle) return true;
    m_audioTaskRunning = true;
    const BaseType_t created = xTaskCreatePinnedToCore(
        audioTaskEntry, "AudioTask", voxone::audio_runtime::kTaskStackBytes,
        this, voxone::audio_runtime::kTaskPriority, &m_audioTaskHandle,
        voxone::audio_runtime::kTaskCore);
    if(created != pdPASS) {
        m_audioTaskRunning = false;
        m_audioTaskHandle = nullptr;
        return false;
    }
    return true;
}

void Audio::stopAudioTask() {
    if(!m_audioTaskHandle) {
        m_audioTaskRunning = false;
        return;
    }
    m_audioTaskRunning = false;
    xTaskNotifyGive(m_audioTaskHandle);
    for(uint8_t i = 0; i < 100 && m_audioTaskHandle; ++i) vTaskDelay(1);
    if(m_audioTaskHandle) {
        vTaskDelete(m_audioTaskHandle);
        m_audioTaskHandle = nullptr;
    }
}

void Audio::audioTaskEntry(void* context) {
    static_cast<Audio*>(context)->audioTaskLoop();
}

void Audio::audioTaskLoop() {
    while(m_audioTaskRunning) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1));
        if(m_audioTaskRunning && m_audioDecodeReady &&
           !m_transportPaused.load(std::memory_order_acquire)) {
            performAudioTask();
            const uint32_t current = uxTaskGetStackHighWaterMark(nullptr);
            uint32_t observed = m_audioTaskStackHwm.load(std::memory_order_relaxed);
            while((observed == 0 || current < observed) &&
                  !m_audioTaskStackHwm.compare_exchange_weak(
                      observed, current, std::memory_order_release,
                      std::memory_order_relaxed)) {}
        }
    }
    m_audioTaskHandle = nullptr;
    vTaskDelete(nullptr);
}

void Audio::requestAudioDecode() {
    if(connectionStopRequested()) return;
    m_audioDecodeReady = true;
    if(m_audioTaskRunning && m_audioTaskHandle) {
        xTaskNotifyGive(m_audioTaskHandle);
        return;
    }
    performAudioTask();
}

void Audio::performAudioTask() {
    if(m_audioTaskMutex) xSemaphoreTakeRecursive(m_audioTaskMutex, portMAX_DELAY);
    if(!connectionStopRequested()) playAudioData();
    if(m_audioTaskMutex) xSemaphoreGiveRecursive(m_audioTaskMutex);
}

void Audio::resetAudioBufferStats() {
    const auto stats = m_audioBufferMetrics.snapshot();
    if(stats.observed) {
        AUDIO_INFO("audio buffer stats: underflows=%lu, min_fill=%u bytes",
                   static_cast<unsigned long>(stats.underflows),
                   static_cast<unsigned>(stats.minimumFillBytes));
    }
    m_audioBufferMetrics.reset();
}

bool Audio::tuneAudioSocket(WiFiClient& socketClient) {
    const int fd = socketClient.fd();
    if(fd < 0) return false;
    if(fd == m_tunedSocketFd) return true;
    const int receiveBytes =
        voxone::audio_runtime::kAudioSocketReceiveBufferBytes;
    if(socketClient.setSocketOption(SOL_SOCKET, SO_RCVBUF, &receiveBytes,
                                    sizeof(receiveBytes)) < 0) {
        return false;
    }
    m_tunedSocketFd = fd;
    AUDIO_INFO("audio TCP receive buffer: %d bytes", receiveBytes);
    return true;
}

//---------------------------------------------------------------------------------------------------------------------
Audio::~Audio() {
    stopAudioTask();
    cancelPendingConnection();
    while(m_connectAttempt.active()) vTaskDelay(1);
    //InBuff.~AudioBuffer(); #215 the AudioBuffer is automatically destroyed by the destructor
    setDefaults();
    if(m_playlistBuff) {free(m_playlistBuff); m_playlistBuff = NULL;}
    if (m_f_i2sInstalled)
        i2s_driver_uninstall((i2s_port_t)m_i2s_num); // #215 free I2S buffer
    if(m_audioTaskMutex) vSemaphoreDelete(m_audioTaskMutex);
    m_audioTaskMutex = nullptr;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::setDefaults() {
    if(m_audioTaskMutex) xSemaphoreTakeRecursive(m_audioTaskMutex, portMAX_DELAY);
    m_pcmResumeFailure.store(0, std::memory_order_release);
    resetAudioBufferStats();
    m_audioDecodeReady = false;
    stopSong();
    initInBuff(); // initialize InputBuffer if not already done
    InBuff.resetBuffer();
    MP3Decoder_FreeBuffers();
    FLACDecoder_FreeBuffers();
    AACDecoder_FreeBuffers();
    if(m_playlistBuff)   {free(m_playlistBuff);     m_playlistBuff = NULL;} // free if stream is not m3u8
    vector_clear_and_shrink(m_playlistURL);
    vector_clear_and_shrink(m_playlistContent);
    m_hashQueue.clear(); m_hashQueue.shrink_to_fit(); // uint32_t vector
    if(!closeLocalFile(kSdFileCloseTimeoutMs))
        AUDIO_ERROR("SD file close deferred after filesystem lock timeout");
    if(_client && !m_connectAttempt.active()) _client->stop();
    _client = static_cast<WiFiClient*>(&client); /* default to *something* so that no NULL deref can happen */
    playI2Sremains();
    m_tsParser.reset();
    m_tsRecoveryPolicy.reset();

    AUDIO_INFO("buffers freed, free Heap: %lu bytes", ESP.getFreeHeap());

    m_f_chunked = false;                                    // Assume not chunked
    m_f_contentLength = false;
    m_f_connectionClose = false;
    m_f_playing = false;
    m_f_ssl = false;
    m_f_metadata = false;
    m_f_firstCall = true;                                   // InitSequence for web stream processing
    m_webFileDataComplete = false;
    m_f_running = false;
    m_f_exthdr = false;                                     // ID3 extended header
    m_f_m3u8data = false;                                   // set again in processM3U8entries() if necessary
    m_f_continue = false;
    m_f_ts = false;

    m_streamType = ST_NONE;
    m_codec = CODEC_NONE;
    m_playlistFormat = FORMAT_NONE;
    m_datamode = AUDIO_NONE;
    m_audioDataStart = 0;
    m_audioDataSize = 0;
    m_wavHeaderParser.reset();
    m_avr_bitrate = 0;                                      // the same as m_bitrate if CBR, median if VBR
    m_bitRate = 0;                                          // Bitrate still unknown
    m_flacBitrateMeter.reset();
    m_bytesNotDecoded = 0;                                  // counts all not decodable bytes
    m_chunkcount = 0;                                       // for chunked streams
    m_chunkLineLength = 0;
    m_chunkState = CHUNK_SIZE;
    m_chunkHasDigits = false;
    m_segmentTransportWatchdog.reset(millis());
    m_contentlength = 0;                                    // If Content-Length is known, count it
    m_curSample = 0;
    m_metaint = 0;                                          // No metaint yet
    m_controlCounter = 0;                                   // Status within readID3data() and readWaveHeader()
    m_channels = 2;                                         // assume stereo #209
    m_streamTitleHash = 0;
    m_ID3Size = 0;
    m_tunedSocketFd = -1;
    if(m_audioTaskMutex) xSemaphoreGiveRecursive(m_audioTaskMutex);
}

bool Audio::closeLocalFile(uint32_t timeoutMs) {
    m_localFileActive = false;
    if(!m_localFile) {
        m_localFileClosePending = false;
        m_localFileUsesSd = false;
        return true;
    }
    SdFileIoGuard fileIo(m_localFileUsesSd, timeoutMs);
    if(!fileIo) {
        m_localFileClosePending = true;
        return false;
    }
    m_localFile.close();
    m_localFileClosePending = false;
    // Keep this flag until after close(): it selects the SD filesystem mutex.
    m_localFileUsesSd = false;
    return true;
}

void Audio::serviceDeferredCleanup() {
    if(m_localFileClosePending && closeLocalFile(0))
        AUDIO_INFO("Deferred SD file close completed");
}

//---------------------------------------------------------------------------------------------------------------------
void Audio::setConnectionTimeout(uint16_t timeout_ms, uint16_t timeout_ms_ssl){
    if(timeout_ms)     m_timeout_ms     = timeout_ms;
    if(timeout_ms_ssl) m_timeout_ms_ssl = timeout_ms_ssl;
}

int Audio::readClient() {
    if(m_localFileActive) {
        SdFileIoGuard fileIo(m_localFileUsesSd);
        if(!fileIo) return -1;
        const int value = m_localFile.read();
        if(value >= 0) ++m_transportProgressBytes;
        return value;
    }
    if(_client) tuneAudioSocket(*_client);
    const int value = _client ? _client->read() : -1;
    if(value >= 0) ++m_transportProgressBytes;
    return value;
}

int Audio::readClient(uint8_t* buffer, size_t length) {
    if(m_localFileActive) {
        SdFileIoGuard fileIo(m_localFileUsesSd);
        if(!fileIo) return -1;
        const int bytes = m_localFile.read(buffer, length);
        if(bytes > 0) m_transportProgressBytes += static_cast<uint32_t>(bytes);
        return bytes;
    }
    if(_client) tuneAudioSocket(*_client);
    const int bytes = _client ? _client->read(buffer, length) : -1;
    if(bytes > 0) m_transportProgressBytes += static_cast<uint32_t>(bytes);
    return bytes;
}

size_t Audio::readClientBytes(char* buffer, size_t length) {
    if(m_localFileActive) {
        SdFileIoGuard fileIo(m_localFileUsesSd);
        if(!fileIo) return 0;
        const size_t bytes = m_localFile.readBytes(buffer, length);
        m_transportProgressBytes += bytes;
        return bytes;
    }
    if(_client) tuneAudioSocket(*_client);
    const size_t bytes = _client ? _client->readBytes(buffer, length) : 0;
    m_transportProgressBytes += bytes;
    return bytes;
}

void Audio::cancelPendingConnection() {
    m_connectAttempt.requestCancel();
}

void Audio::connectTask(void* pvParams) {
  ConnectParams* params = static_cast<ConnectParams*>(pvParams);
  Audio* self = params->instance;
  WiFiClient* const connectClient = params->client;
  const bool connected = connectClient &&
      connectClient->connect(params->hostwoext, params->port,
                             params->timeoutMs);
  const auto completion = self->m_connectAttempt.complete(
      connected, [params]() {
        free(params->hostwoext);
        delete params;
      }, [connectClient, connected]() {
        if (connected && connectClient) connectClient->stop();
      });
  if (completion == voxone::radio::ConnectCompletion::Invalid)
    AUDIO_ERROR("Connect worker completed in an invalid state");
  self->m_connectTaskStackHwm.store(
      uxTaskGetStackHighWaterMark(nullptr), std::memory_order_release);
  vTaskDelete(nullptr);
}

//---------------------------------------------------------------------------------------------------------------------
bool Audio::connecttohost(const char* host, const char* user, const char* pwd) {
    if (connectionStopRequested()) return false;
    return connectToHost(host, user, pwd, true);
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::connecttoFS(fs::FS& fs, const char* path) {
    if(!path || !path[0] || strlen(path) >= 256) return false;
    const char* extension = strrchr(path, '.');
    char normalized[8]{};
    if(extension) {
        size_t index = 0;
        for(++extension; *extension && index + 1 < sizeof(normalized);
            ++extension, ++index) {
            normalized[index] = static_cast<char>(tolower(
                static_cast<unsigned char>(*extension)));
        }
    }
    uint8_t localCodec = CODEC_NONE;
    if(!strcmp(normalized, "mp3")) localCodec = CODEC_MP3;
    else if(!strcmp(normalized, "aac")) localCodec = CODEC_AAC;
    else if(!strcmp(normalized, "m4a")) localCodec = CODEC_M4A;
    else if(!strcmp(normalized, "wav")) localCodec = CODEC_WAV;
    else if(!strcmp(normalized, "flac")) localCodec = CODEC_FLAC;
    else {
        AUDIO_ERROR("Unsupported local audio format");
        return false;
    }

    setDefaults();
    if(m_localFileClosePending) {
        AUDIO_ERROR("Previous SD file is still awaiting close");
        return false;
    }
    m_codec = localCodec;
    m_localFileUsesSd = voxone::sd_card::filesystem() == &fs;
    uint32_t localFileSize = 0;
    {
        SdFileIoGuard fileIo(m_localFileUsesSd);
        if(!fileIo) {
            m_localFileUsesSd = false;
            AUDIO_ERROR("SD filesystem is busy");
            return false;
        }
        m_localFile = fs.open(path, FILE_READ);
        if(!m_localFile || m_localFile.isDirectory() || m_localFile.size() == 0 ||
           m_localFile.size() > UINT32_MAX) {
            if(m_localFile) m_localFile.close();
            m_localFileUsesSd = false;
            AUDIO_ERROR("Failed to open local audio file");
            return false;
        }
        localFileSize = static_cast<uint32_t>(m_localFile.size());

        uint8_t header[12]{};
        const size_t headerBytes = m_localFile.read(header, sizeof(header));
        const bool plausibleHeader =
            (localCodec == CODEC_MP3 && headerBytes >= 3 &&
             ((!memcmp(header, "ID3", 3)) ||
              (header[0] == 0xff && (header[1] & 0xe0) == 0xe0))) ||
            (localCodec == CODEC_AAC && headerBytes >= 2 &&
             header[0] == 0xff && (header[1] & 0xf0) == 0xf0) ||
            (localCodec == CODEC_M4A && headerBytes >= 8 &&
             !memcmp(header + 4, "ftyp", 4)) ||
            (localCodec == CODEC_WAV && headerBytes >= 12 &&
             !memcmp(header, "RIFF", 4) && !memcmp(header + 8, "WAVE", 4)) ||
            (localCodec == CODEC_FLAC && headerBytes >= 4 &&
             !memcmp(header, "fLaC", 4));
        if(!plausibleHeader || !m_localFile.seek(0)) {
            m_localFile.close();
            m_localFileUsesSd = false;
            AUDIO_ERROR("Local file header does not match its supported format");
            return false;
        }
    }

    m_contentlength = localFileSize;
    m_streamType = ST_WEBFILE;
    m_f_chunked = false;
    m_controlCounter = 0;
    m_f_firstCall = true;
    m_webFileDataComplete = false;
    m_localFileActive = true;
    strlcpy(m_lastHost, path, sizeof(m_lastHost));
    setDatamode(AUDIO_DATA);
    if(!initializeDecoder()) {
        if(!closeLocalFile(kSdFileCloseTimeoutMs))
            AUDIO_ERROR("SD file close deferred after decoder init failure");
        return false;
    }
    m_f_running = true;
    AUDIO_INFO("Reading local file: \"%s\" (%lu bytes)", path,
               static_cast<unsigned long>(m_contentlength));
    return true;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::connectToHost(const char* host, const char* user, const char* pwd,
                          bool startResolution) {
    // user and pwd for authentification only, can be empty

    if(host == NULL) {
        AUDIO_INFO("Hostaddress is empty");
        if(audio_error) audio_error("Hostaddress is empty");
        return false;
    }

    const size_t lenHost = strlen(host);

    constexpr size_t kMaxHostInputLength =
        voxone::radio::kMaxResolvedUrlLength - 10;
    if(lenHost >= kMaxHostInputLength) {
        AUDIO_INFO("Hostaddress is too long");
        if(audio_error) audio_error("Hostaddress is too long");
        return false;
    }

    char* l_host = (char*)malloc(lenHost + 10);
    if(!l_host) return resolutionError("out of memory resolving URL");
    if(strstr(host, "://")) strcpy(l_host, host);
    else {strcpy(l_host, "http://"); strcat(l_host, host);}

    char normalizedHost[voxone::radio::kMaxResolvedUrlLength];
    const auto urlResult = voxone::radio::resolveRelativeUrl(
        l_host, l_host, normalizedHost, sizeof(normalizedHost));
    if(urlResult != voxone::radio::UrlResolutionResult::Ok) {
        free(l_host);
        return resolutionError(
            urlResult == voxone::radio::UrlResolutionResult::UnsupportedScheme
                ? "unsupported URL scheme" : "malformed URL");
    }
    strcpy(l_host, normalizedHost);
    if(startResolution) m_urlHopBudget.reset(l_host);

    voxone::radio::OwnedCString strippedHost;
    if(!strippedHost.assign(startsWith(l_host, "https") ? l_host + 8
                                                          : l_host + 7)) {
        free(l_host);
        return resolutionError("out of memory preparing URL");
    }
    char* h_host = strippedHost.get(); // l_host without http:// or https://

    // initializationsequence
    int16_t pos_slash;                                        // position of "/" in hostname
    int16_t pos_colon;                                        // position of ":" in hostname
    int16_t pos_ampersand;                                    // position of "&" in hostname
    uint16_t port = 80;                                       // port number

    // In the URL there may be an extension, like noisefm.ru:8000/play.m3u&t=.m3u
    pos_slash     = indexOf(h_host, "/", 0);
    pos_colon     = indexOf(h_host, ":", 0);
        if(isalpha(h_host[pos_colon + 1])) pos_colon = -1; // no portnumber follows
    pos_ampersand = indexOf(h_host, "&", 0);

    voxone::radio::UrlRequestParts requestParts;
    if(!requestParts.assign(h_host, pos_slash)) {
        free(l_host);
        return resolutionError("out of memory preparing URL parts");
    }
    char *hostwoext = requestParts.authority();               // "skonto.ls.lv:8002"
    char *extension = requestParts.path();                    // "/mp3"
    urlencode(extension, requestParts.pathCapacity(), true);

    if((pos_colon >= 0) && ((pos_ampersand == -1) or (pos_ampersand > pos_colon))){
        port = atoi(h_host + pos_colon + 1);// Get portnumber as integer
        hostwoext[pos_colon] = '\0';// Host without portnumber
    }

    AUDIO_INFO("Connect to new host: \"%s\"", l_host);
    setDefaults(); // no need to stop clients if connection is established (default is true)

    if(startsWith(l_host, "https")) m_f_ssl = true;
    else                            m_f_ssl = false;

    // authentification
    const size_t userLength = strlen(user);
    const size_t passwordLength = strlen(pwd);
    if(userLength > UINT8_MAX || passwordLength > UINT8_MAX ||
       userLength > UINT8_MAX - passwordLength) {
        free(l_host);
        return resolutionError("HTTP credentials are too long");
    }
    const size_t auth = userLength + passwordLength;
    char toEncode[auth + 2];
    toEncode[0] = '\0';
    strcat(toEncode, user);
    strcat(toEncode, ":");
    strcat(toEncode, pwd);
    char authorization[base64_encode_expected_len(strlen(toEncode)) + 1];
    authorization[0] = '\0';
    b64encode((const char*)toEncode, strlen(toEncode), authorization);

    //  AUDIO_INFO("Connect to \"%s\" on port %d, extension \"%s\"", hostwoext, port, extension);

    voxone::radio::HttpRequestHeader requestHeader;
    const auto headerResult = requestHeader.build(
        extension, hostwoext, auth > 0 ? authorization : nullptr,
        kVoxOneUserAgentHeader, true);
    if(headerResult != voxone::radio::HttpRequestBuildResult::Ok) {
        free(l_host);
        return resolutionError(
            headerResult == voxone::radio::HttpRequestBuildResult::NoMemory
                ? "out of memory building HTTP request"
                : "HTTP request header is too large");
    }

    if(ESP_ARDUINO_VERSION_MAJOR == 2 && ESP_ARDUINO_VERSION_MINOR == 0 && ESP_ARDUINO_VERSION_PATCH >= 3 && MAX_AUDIO_SOCKET_TIMEOUT){
        m_timeout_ms_ssl = UINT16_MAX;  // bug in v2.0.3 if hostwoext is a IPaddr not a name
        m_timeout_ms = UINT16_MAX;  // [WiFiClient.cpp:253] connect(): select returned due to timeout 250 ms for fd 48
    }
    bool res = true; // no need to reconnect if connection exists

    if(m_f_ssl){ _client = static_cast<WiFiClient*>(&clientsecure); if(port == 80) port = 443;}
    else       { _client = static_cast<WiFiClient*>(&client);}

    uint32_t t = millis();
    const uint16_t connectTimeout = m_f_ssl ? m_timeout_ms_ssl : m_timeout_ms;
    if(m_f_Log) AUDIO_INFO("connect to %s on port %d path %s", hostwoext, port, extension);
    if (connectionStopRequested()) {
      free(l_host);
      return false;
    }
    if(!config.runtimeSnapshot().watchdog){
      res = _client->connect(hostwoext, port, connectTimeout);
    }else{
      res = false;
      if (!m_connectAttempt.begin()) {
        AUDIO_ERROR("Connection worker is still active");
      } else {
        char* taskHost = strdup(hostwoext);
        ConnectParams* params = taskHost
            ? new (std::nothrow) ConnectParams{
                  taskHost, port, connectTimeout, _client, this}
            : nullptr;
        if (!params) {
          free(taskHost);
          m_connectAttempt.complete(false, []() {}, []() {});
          AUDIO_ERROR("Cannot allocate connection worker parameters");
        } else if (xTaskCreatePinnedToCore(
                       connectTask, "ConnectTask", WATCHDOG_TASK_SIZE, params,
                       WATCHDOG_TASK_PRIORITY, nullptr, WATCHDOG_TASK_CORE_ID) !=
                   pdPASS) {
          m_connectAttempt.complete(false, [params]() {
            free(params->hostwoext);
            delete params;
          }, []() {});
          AUDIO_ERROR("Cannot create connection worker");
        } else {
          for(;;) {
            if (connectionStopRequested()) m_connectAttempt.requestCancel();
            if (!m_connectAttempt.active()) break;
            if (m_connectAttempt.cancellationRequested()) break;
            if (voxone::radio::connectWaitExpired(t, millis(), connectTimeout)) {
              m_connectAttempt.requestCancel();
              if (m_connectAttempt.cancellationRequested()) break;
              // The worker already owns finalization. It no longer performs
              // network I/O, so wait for its bounded cleanup publication.
            }
            vTaskDelay(10);
          }
          res = m_connectAttempt.succeeded();
          if (m_connectAttempt.cancellationRequested())
            AUDIO_INFO("Connection attempt canceled or timed out");
        }
      }
    }
    if (connectionStopRequested()) res = false;
    if(res){
        uint32_t dt = millis() - t;
        strcpy(m_lastHost, l_host);
        AUDIO_INFO("%s has been established in %lu ms, free Heap: %lu bytes",
                    m_f_ssl?"SSL":"Connection", dt, ESP.getFreeHeap());
        m_f_running = true;
    }

    m_expectedCodec = CODEC_NONE;
    m_expectedPlsFmt = FORMAT_NONE;

    if(res){
        _client->print(requestHeader.get());
        if(endsWith(extension, ".mp3"))   m_expectedCodec = CODEC_MP3;
        if(endsWith(extension, ".aac"))   m_expectedCodec = CODEC_AAC;
        if(endsWith(extension, ".wav"))   m_expectedCodec = CODEC_WAV;
        if(endsWith(extension, ".m4a"))   m_expectedCodec = CODEC_M4A;
        if(endsWith(extension, ".flac"))  m_expectedCodec = CODEC_FLAC;
        if(endsWith(extension, ".asx"))  m_expectedPlsFmt = FORMAT_ASX;
        if(endsWith(extension, ".m3u"))  m_expectedPlsFmt = FORMAT_M3U;
        if(endsWith(extension, ".m3u8")) m_expectedPlsFmt = FORMAT_M3U8;
        if(endsWith(extension, ".pls"))  m_expectedPlsFmt = FORMAT_PLS;

        setDatamode(HTTP_RESPONSE_HEADER);   // Handle header
        m_streamType = ST_WEBSTREAM;
    }
    else{
        AUDIO_INFO("Request %s failed!", l_host);
        AUDIO_ERROR("Request %s failed!", l_host);
        if(audio_showstation) audio_showstation("");
        if(audio_showstreamtitle) audio_showstreamtitle("");
        if(audio_icydescription) audio_icydescription("");
        if(audio_icyurl) audio_icyurl("");
        m_lastHost[0] = 0;
    }
    if(l_host   ) {free(l_host);    l_host    = NULL;}
    return res;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::resolutionError(const char* reason) {
    AUDIO_INFO("URL resolution failed: %s", reason);
    AUDIO_ERROR("URL resolution failed: %s", reason);
    if(_client) _client->stop();
    if(m_playlistBuff) {free(m_playlistBuff); m_playlistBuff = NULL;}
    vector_clear_and_shrink(m_playlistURL);
    vector_clear_and_shrink(m_playlistContent);
    m_hashQueue.clear();
    m_hashQueue.shrink_to_fit();
    setDatamode(AUDIO_NONE);
    stopSong();
    return false;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::followResolutionUrl(const char* host, const char* source) {
    if(!host || !host[0]) return resolutionError("playlist or redirect has no URL");
    const auto hop = m_urlHopBudget.follow(host);
    if(hop == voxone::radio::UrlHopResult::Loop)
        return resolutionError("playlist/redirect loop detected");
    if(hop == voxone::radio::UrlHopResult::LimitExceeded)
        return resolutionError("playlist/redirect hop limit exceeded");
    AUDIO_INFO("Follow %s URL (%u/%u): %s", source, m_urlHopBudget.hops(),
               voxone::radio::kMaxResolutionHops, host);
    const uint32_t resumeSamples = m_pcmResumeBaseSamples.load(std::memory_order_acquire);
    const uint32_t resumeRate = m_pcmResumeRate;
    const bool connected = connectToHost(host, "", "", false);
    if(connected && resumeSamples) setPcmResumeTarget(resumeSamples, resumeRate);
    return connected;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::httpPrint(const char* host) {
    // user and pwd for authentification only, can be empty

    const auto failRequest = [this](const char* reason) -> bool {
        AUDIO_ERROR("HLS HTTP request failed: %s", reason);
        if(_client) _client->stop();
        setDatamode(AUDIO_NONE);
        stopSong();
        return false;
    };

    if(host == NULL) {
        AUDIO_INFO("Hostaddress is empty");
        return failRequest("empty host");
    }

    voxone::radio::OwnedCString strippedHost;
    if(!strippedHost.assign(m_f_ssl ? host + 8 : host + 7)) {
        return failRequest("out of memory preparing URL");
    }
    char* h_host = strippedHost.get(); // host without http:// or https://

    int16_t pos_slash;                                        // position of "/" in hostname
    int16_t pos_colon;                                        // position of ":" in hostname
    int16_t pos_ampersand;                                    // position of "&" in hostname
    uint16_t port = 80;                                       // port number

    // In the URL there may be an extension, like noisefm.ru:8000/play.m3u&t=.m3u
    pos_slash     = indexOf(h_host, "/", 0);
    pos_colon     = indexOf(h_host, ":", 0);
        if(isalpha(h_host[pos_colon + 1])) pos_colon = -1; // no portnumber follows
    pos_ampersand = indexOf(h_host, "&", 0);

    voxone::radio::UrlRequestParts requestParts;
    if(!requestParts.assign(h_host, pos_slash)) {
        return failRequest("out of memory preparing URL parts");
    }
    char *hostwoext = requestParts.authority();
    char *extension = requestParts.path();
    urlencode(extension, requestParts.pathCapacity(), true);

    if((pos_colon >= 0) && ((pos_ampersand == -1) or (pos_ampersand > pos_colon))){
        port = atoi(h_host + pos_colon + 1);// Get portnumber as integer
        hostwoext[pos_colon] = '\0';// Host without portnumber
    }

    AUDIO_INFO("new request: \"%s\"", host);

    voxone::radio::HttpRequestHeader requestHeader;
    const auto headerResult = requestHeader.build(
        extension, hostwoext, nullptr, kVoxOneUserAgentHeader, false);
    if(headerResult != voxone::radio::HttpRequestBuildResult::Ok) {
        return failRequest(
            headerResult == voxone::radio::HttpRequestBuildResult::NoMemory
                ? "out of memory building request header"
                : "invalid or oversized request header");
    }

    if(m_f_ssl){ _client = static_cast<WiFiClient*>(&clientsecure); if(port == 80) port = 443;}
    else       { _client = static_cast<WiFiClient*>(&client);}

    const bool reconnect = voxone::radio::httpConnectionMustReconnect(
        m_f_connectionClose, _client->connected());
    if(m_f_connectionClose) {
        _client->stop();
        m_f_connectionClose = false;
    }
    if(reconnect){
        AUDIO_INFO("The host has disconnected, reconnecting");
        if(!_client->connect(hostwoext, port)){
            log_e("connection lost");
            return failRequest("connection failed");
        }
    }
    const size_t requestLength = strlen(requestHeader.get());
    const size_t requestBytes = _client->print(requestHeader.get());
    if(!voxone::radio::httpRequestWriteComplete(requestLength, requestBytes))
        return failRequest("incomplete request write");

    if(endsWith(extension, ".mp3"))   m_expectedCodec = CODEC_MP3;
    if(endsWith(extension, ".aac"))   m_expectedCodec = CODEC_AAC;
    if(endsWith(extension, ".wav"))   m_expectedCodec = CODEC_WAV;
    if(endsWith(extension, ".m4a"))   m_expectedCodec = CODEC_M4A;
    if(endsWith(extension, ".flac"))  m_expectedCodec = CODEC_FLAC;
    if(endsWith(extension, ".asx"))  m_expectedPlsFmt = FORMAT_ASX;
    if(endsWith(extension, ".m3u"))  m_expectedPlsFmt = FORMAT_M3U;
    if(endsWith(extension, ".m3u8")) m_expectedPlsFmt = FORMAT_M3U8;
    if(endsWith(extension, ".pls"))  m_expectedPlsFmt = FORMAT_PLS;

    setDatamode(HTTP_RESPONSE_HEADER);   // Handle header
    m_streamType = ST_WEBSTREAM;
    m_contentlength = 0;
    m_f_contentLength = false;
    m_f_chunked = false;

    return true;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::urlencode(char* buff, uint16_t buffLen, bool spacesOnly) {
    if(!voxone::radio::urlEncodeInPlace(buff, buffLen, spacesOnly))
        log_e("urlencode buffer too small");
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::showID3Tag(const char* tag, const char* value){

    chbuf[0] = 0;
    // V2.2
    if(!strcmp(tag, "CNT")) sprintf(chbuf, "Play counter: %s", value);
    // if(!strcmp(tag, "COM")) sprintf(chbuf, "Comments: %s", value);
    if(!strcmp(tag, "CRA")) sprintf(chbuf, "Audio encryption: %s", value);
    if(!strcmp(tag, "CRM")) sprintf(chbuf, "Encrypted meta frame: %s", value);
    if(!strcmp(tag, "ETC")) sprintf(chbuf, "Event timing codes: %s", value);
    if(!strcmp(tag, "EQU")) sprintf(chbuf, "Equalization: %s", value);
    if(!strcmp(tag, "IPL")) sprintf(chbuf, "Involved people list: %s", value);
    if(!strcmp(tag, "PIC")) sprintf(chbuf, "Attached picture: %s", value);
    if(!strcmp(tag, "SLT")) sprintf(chbuf, "Synchronized lyric/text: %s", value);
    if(!strcmp(tag, "TAL")) { sprintf(chbuf, "Album/Movie/Show title: %s", value); if(audio_id3album) audio_id3album(value); }
    if(!strcmp(tag, "TBP")) sprintf(chbuf, "BPM (Beats Per Minute): %s", value);
    if(!strcmp(tag, "TCM")) sprintf(chbuf, "Composer: %s", value);
    if(!strcmp(tag, "TCO")) sprintf(chbuf, "Content type: %s", value);
    if(!strcmp(tag, "TCR")) sprintf(chbuf, "Copyright message: %s", value);
    if(!strcmp(tag, "TDA")) sprintf(chbuf, "Date: %s", value);
    if(!strcmp(tag, "TDY")) sprintf(chbuf, "Playlist delay: %s", value);
    if(!strcmp(tag, "TEN")) sprintf(chbuf, "Encoded by: %s", value);
    if(!strcmp(tag, "TFT")) sprintf(chbuf, "File type: %s", value);
    if(!strcmp(tag, "TIM")) sprintf(chbuf, "Time: %s", value);
    if(!strcmp(tag, "TKE")) sprintf(chbuf, "Initial key: %s", value);
    if(!strcmp(tag, "TLA")) sprintf(chbuf, "Language(s): %s", value);
    if(!strcmp(tag, "TLE")) sprintf(chbuf, "Length: %s", value);
    if(!strcmp(tag, "TMT")) sprintf(chbuf, "Media type: %s", value);
    if(!strcmp(tag, "TOA")) sprintf(chbuf, "Original artist(s)/performer(s): %s", value);
    if(!strcmp(tag, "TOF")) sprintf(chbuf, "Original filename: %s", value);
    if(!strcmp(tag, "TOL")) sprintf(chbuf, "Original Lyricist(s)/text writer(s): %s", value);
    if(!strcmp(tag, "TOR")) sprintf(chbuf, "Original release year: %s", value);
    if(!strcmp(tag, "TOT")) sprintf(chbuf, "Original album/Movie/Show title: %s", value);
    if(!strcmp(tag, "TP1")) { sprintf(chbuf, "Lead artist(s)/Lead performer(s)/Soloist(s)/Performing group: %s", value); if(audio_id3artist) audio_id3artist(value); }
    if(!strcmp(tag, "TP2")) sprintf(chbuf, "Band/Orchestra/Accompaniment: %s", value);
    if(!strcmp(tag, "TP3")) sprintf(chbuf, "Conductor/Performer refinement: %s", value);
    if(!strcmp(tag, "TP4")) sprintf(chbuf, "Interpreted, remixed, or otherwise modified by: %s", value);
    if(!strcmp(tag, "TPA")) sprintf(chbuf, "Part of a set: %s", value);
    if(!strcmp(tag, "TPB")) sprintf(chbuf, "Publisher: %s", value);
    if(!strcmp(tag, "TRC")) sprintf(chbuf, "ISRC (International Standard Recording Code): %s", value);
    if(!strcmp(tag, "TRD")) sprintf(chbuf, "Recording dates: %s", value);
    if(!strcmp(tag, "TRK")) sprintf(chbuf, "Track number/Position in set: %s", value);
    if(!strcmp(tag, "TSI")) sprintf(chbuf, "Size: %s", value);
    if(!strcmp(tag, "TSS")) sprintf(chbuf, "Software/hardware and settings used for encoding: %s", value);
    if(!strcmp(tag, "TT1")) sprintf(chbuf, "Content group description: %s", value);
    if(!strcmp(tag, "TT2")) { sprintf(chbuf, "Title/Songname/Content description: %s", value); if(audio_id3title) audio_id3title(value); }
    if(!strcmp(tag, "TT3")) sprintf(chbuf, "Subtitle/Description refinement: %s", value);
    if(!strcmp(tag, "TXT")) sprintf(chbuf, "Lyricist/text writer: %s", value);
    if(!strcmp(tag, "TXX")) sprintf(chbuf, "User defined text information frame: %s", value);
    if(!strcmp(tag, "TYE")) sprintf(chbuf, "Year: %s", value);
    if(!strcmp(tag, "UFI")) sprintf(chbuf, "Unique file identifier: %s", value);
    if(!strcmp(tag, "ULT")) sprintf(chbuf, "Unsychronized lyric/text transcription: %s", value);
    if(!strcmp(tag, "WAF")) sprintf(chbuf, "Official audio file webpage: %s", value);
    if(!strcmp(tag, "WAR")) sprintf(chbuf, "Official artist/performer webpage: %s", value);
    if(!strcmp(tag, "WAS")) sprintf(chbuf, "Official audio source webpage: %s", value);
    if(!strcmp(tag, "WCM")) sprintf(chbuf, "Commercial information: %s", value);
    if(!strcmp(tag, "WCP")) sprintf(chbuf, "Copyright/Legal information: %s", value);
    if(!strcmp(tag, "WPB")) sprintf(chbuf, "Publishers official webpage: %s", value);
    if(!strcmp(tag, "WXX")) sprintf(chbuf, "User defined URL link frame: %s", value);

    // V2.3 V2.4 tags
    // if(!strcmp(tag, "COMM")) sprintf(chbuf, "Comment: %s", value);
    if(!strcmp(tag, "OWNE")) sprintf(chbuf, "Ownership: %s", value);
    // if(!strcmp(tag, "PRIV")) sprintf(chbuf, "Private: %s", value);
    if(!strcmp(tag, "SYLT")) sprintf(chbuf, "SynLyrics: %s", value);
    if(!strcmp(tag, "TALB")) { sprintf(chbuf, "Album: %s", value); if(audio_id3album) audio_id3album(value); }
    if(!strcmp(tag, "TBPM")) sprintf(chbuf, "BeatsPerMinute: %s", value);
    if(!strcmp(tag, "TCMP")) sprintf(chbuf, "Compilation: %s", value);
    if(!strcmp(tag, "TCOM")) sprintf(chbuf, "Composer: %s", value);
    if(!strcmp(tag, "TCON")) sprintf(chbuf, "ContentType: %s", value);
    if(!strcmp(tag, "TCOP")) sprintf(chbuf, "Copyright: %s", value);
    if(!strcmp(tag, "TDAT")) sprintf(chbuf, "Date: %s", value);
    if(!strcmp(tag, "TEXT")) sprintf(chbuf, "Lyricist: %s", value);
    if(!strcmp(tag, "TIME")) sprintf(chbuf, "Time: %s", value);
    if(!strcmp(tag, "TIT1")) sprintf(chbuf, "Grouping: %s", value);
    if(!strcmp(tag, "TIT2")) { sprintf(chbuf, "Title: %s", value); if(audio_id3title) audio_id3title(value); }
    if(!strcmp(tag, "TIT3")) sprintf(chbuf, "Subtitle: %s", value);
    if(!strcmp(tag, "TLAN")) sprintf(chbuf, "Language: %s", value);
    if(!strcmp(tag, "TLEN")) sprintf(chbuf, "Length (ms): %s", value);
    if(!strcmp(tag, "TMED")) sprintf(chbuf, "Media: %s", value);
    if(!strcmp(tag, "TOAL")) sprintf(chbuf, "OriginalAlbum: %s", value);
    if(!strcmp(tag, "TOPE")) sprintf(chbuf, "OriginalArtist: %s", value);
    if(!strcmp(tag, "TORY")) sprintf(chbuf, "OriginalReleaseYear: %s", value);
    if(!strcmp(tag, "TPE1")) { sprintf(chbuf, "Artist: %s", value); if(audio_id3artist) audio_id3artist(value); }
    if(!strcmp(tag, "TPE2")) sprintf(chbuf, "Band: %s", value);
    if(!strcmp(tag, "TPE3")) sprintf(chbuf, "Conductor: %s", value);
    if(!strcmp(tag, "TPE4")) sprintf(chbuf, "InterpretedBy: %s", value);
    if(!strcmp(tag, "TPOS")) sprintf(chbuf, "PartOfSet: %s", value);
    if(!strcmp(tag, "TPUB")) sprintf(chbuf, "Publisher: %s", value);
    if(!strcmp(tag, "TRCK")) sprintf(chbuf, "Track: %s", value);
    if(!strcmp(tag, "TSSE")) sprintf(chbuf, "SettingsForEncoding: %s", value);
    if(!strcmp(tag, "TRDA")) sprintf(chbuf, "RecordingDates: %s", value);
    if(!strcmp(tag, "TXXX")) sprintf(chbuf, "UserDefinedText: %s", value);
    if(!strcmp(tag, "TYER")) sprintf(chbuf, "Year: %s", value);
    if(!strcmp(tag, "USER")) sprintf(chbuf, "TermsOfUse: %s", value);
    if(!strcmp(tag, "USLT")) sprintf(chbuf, "Lyrics: %s", value);
    if(!strcmp(tag, "WOAR")) sprintf(chbuf, "OfficialArtistWebpage: %s", value);
    if(!strcmp(tag, "XDOR")) sprintf(chbuf, "OriginalReleaseTime: %s", value);

    latinToUTF8(chbuf, sizeof(chbuf));
    if(chbuf[0] != 0) if(audio_id3data) audio_id3data(chbuf);
}
//---------------------------------------------------------------------------------------------------------------------
static void unicode2utf8_bounded(char* buff, uint32_t len, size_t cap){
    // converts unicode in UTF-8, buff contains the string to be converted up to len
    // range U+1 ... U+FFFF
    // Bounded (H2): buff provides cap bytes; the input is buff[0..len-1] plus the byte buff[len]
    // (terminator written by the caller), so len < cap is required. The result is written in place,
    // at most cap - 1 bytes of UTF-8 plus NUL; a character that does not fit completely is dropped
    // together with everything after it (no partial UTF-8 sequence).
    if(cap == 0) return;
    if(len >= cap) {buff[0] = 0; return;}          // contract violation: input must lie inside the buffer
    uint8_t* tmpbuff = (uint8_t*)malloc(cap);      // result never exceeds cap - 1 bytes
    if(!tmpbuff) {log_e("out of memory"); return;}
    bool bitorder = false;
    uint16_t j = 0;
    uint16_t k = 0;
    uint16_t m = 0;
    uint8_t uni_h = 0;
    uint8_t uni_l = 0;

    while(m + 1 < len) {
        if((buff[m] == 0xFE) && (buff[m + 1] == 0xFF)) {
            bitorder = true;
            j = m + 2;
        }  // LSB/MSB
        if((buff[m] == 0xFF) && (buff[m + 1] == 0xFE)) {
            bitorder = false;
            j = m + 2;
        }  // MSB/LSB
        m++;
    } // seek for last bitorder
    m = 0;
    if(j > 0) {
        for(k = j; k < len; k += 2) {
            if(bitorder == true) {
                uni_h = (uint8_t)buff[k];
                uni_l = (uint8_t)buff[k + 1];
            }
            else {
                uni_l = (uint8_t)buff[k];
                uni_h = (uint8_t)buff[k + 1];
            }

            uint16_t uni_hl = ((uni_h << 8) | uni_l);
            size_t need = (uni_hl < 0X80) ? 1 : (uni_hl < 0X800) ? 2 : 3;
            if(m + need > cap - 1) break;              // next character does not fit completely: stop before it

            if (uni_hl < 0X80){
                tmpbuff[m] = uni_l;
                m++;
            }
            else if (uni_hl < 0X800) {
                tmpbuff[m]= ((uni_hl >> 6) | 0XC0);
                m++;
                tmpbuff[m] =((uni_hl & 0X3F) | 0X80);
                m++;
            }
            else {
                tmpbuff[m] = ((uni_hl >> 12) | 0XE0);
                m++;
                tmpbuff[m] = (((uni_hl >> 6) & 0X3F) | 0X80);
                m++;
                tmpbuff[m] = ((uni_hl & 0X3F) | 0X80);
                m++;
            }
        }
    }
    buff[m] = 0;
    memcpy(buff, tmpbuff, m);
    if(tmpbuff){free(tmpbuff); tmpbuff = NULL;}
}
void Audio::unicode2utf8(char* buff, uint32_t len){
    // only len input bytes plus the terminator are known to exist here; the ID3 parser uses the bounded form
    unicode2utf8_bounded(buff, len, (size_t)len + 1);
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::latinToUTF8(char* buff, size_t bufflen){
    // most stations send  strings in UTF-8 but a few sends in latin. To standardize this, all latin strings are
    // converted to UTF-8. If UTF-8 is already present, nothing is done and true is returned.
    // A conversion to UTF-8 extends the string. Therefore it is necessary to know the buffer size. If the converted
    // string does not fit into the buffer, false is returned
    // utf8 bytelength: >=0xF0 3 bytes, >=0xE0 2 bytes, >=0xC0 1 byte, e.g. e293ab is ⓫

    uint16_t pos = 0;
    uint8_t  ext_bytes = 0;
    uint16_t len = strlen(buff);
    uint8_t  c;

    while(pos < len){
        c = buff[pos];
        if(c >= 0xC2) {    // is UTF8 char
            pos++;
            if(c >= 0xC0 && buff[pos] < 0x80) {ext_bytes++; pos++;}
            if(c >= 0xE0 && buff[pos] < 0x80) {ext_bytes++; pos++;}
            if(c >= 0xF0 && buff[pos] < 0x80) {ext_bytes++; pos++;}
        }
        else pos++;
    }
    if(!ext_bytes) return true; // is UTF-8, do nothing

    pos = 0;

    while(buff[pos] != 0){
        len = strlen(buff);
        if(buff[pos] >= 0x80 && buff[pos+1] < 0x80){       // is not UTF8, is latin?
            for(int i = len+1; i > pos; i--){
                buff[i+1] = buff[i];
            }
            uint8_t c = buff[pos];
            buff[pos++] = 0xc0 | ((c >> 6) & 0x1f);      // 2+1+5 bits
            buff[pos++] = 0x80 | ((char)c & 0x3f);       // 1+1+6 bits
        }
        pos++;
        if(pos > bufflen -3){
            buff[bufflen -1] = '\0';
            return false; // do not overwrite
        }
    }
    return true;
}
//---------------------------------------------------------------------------------------------------------------------
size_t Audio::readAudioHeader(uint32_t bytes){
    size_t bytesReaded = 0;
    if(m_codec == CODEC_WAV){
        int res = read_WAV_Header(InBuff.getReadPtr(), bytes);
        if(res >= 0) bytesReaded = res;
        else{ // error, skip header
            m_controlCounter = 100;
            eofHeader = true;
        }
    }
    if(m_codec == CODEC_MP3){
        int res = read_ID3_Header(InBuff.getReadPtr(), bytes);
        if(res >= 0) bytesReaded = res;
        else{ // error, skip header
            m_controlCounter = 100;
            eofHeader = true;
        }
    }
    if(m_codec == CODEC_M4A){
        int res = read_M4A_Header(InBuff.getReadPtr(), bytes);
        if(res >= 0) bytesReaded = res;
        else{ // error, skip header
            m_controlCounter = 100;
            eofHeader = true;
        }
    }
    if(m_codec == CODEC_AAC){
        // stream only, no header
        m_audioDataSize = m_contentlength;
        m_controlCounter = 100;
        eofHeader = true;
    }
    if(m_codec == CODEC_FLAC){
        int res = read_FLAC_Header(InBuff.getReadPtr(), bytes);
        if(res >= 0) bytesReaded = res;
        else{ // error, skip header
            stopSong();
            m_controlCounter = 100;
            eofHeader = true;
        }
    }
    if(!isRunning()){
        log_e("Processing stopped due to invalid audio header");
        return 0;
    }
    return bytesReaded;
}
//---------------------------------------------------------------------------------------------------------------------
int Audio::read_WAV_Header(uint8_t* data, size_t len) {
    const voxone::audio::WavHeaderResult result =
        m_wavHeaderParser.parse(data, len);
    if(result.status == voxone::audio::WavHeaderStatus::Invalid) {
        AUDIO_ERROR("Invalid RIFF/WAVE header");
        stopSong();
        return -1;
    }
    if(result.status == voxone::audio::WavHeaderStatus::NeedMoreData)
        return 0;

    if(m_wavHeaderParser.formatReady() && m_controlCounter < 2) {
        const uint16_t fc = m_wavHeaderParser.formatCode();
        const uint16_t nic = m_wavHeaderParser.channels();
        const uint32_t sr = m_wavHeaderParser.sampleRate();
        const uint32_t dr = m_wavHeaderParser.byteRate();
        const uint16_t dbs = m_wavHeaderParser.blockAlign();
        const uint16_t bps = m_wavHeaderParser.bitsPerSample();
        AUDIO_INFO("FormatCode: %u", fc);
        AUDIO_INFO("DataRate: %lu", static_cast<unsigned long>(dr));
        AUDIO_INFO("DataBlockSize: %u", dbs);
        AUDIO_INFO("BitsPerSample: %u", bps);
        setBitsPerSample(bps);
        setChannels(nic);
        setSampleRate(sr);
        setBitrate(nic * sr * bps);
        m_controlCounter = 2;
    } else if(m_controlCounter == 0) {
        m_controlCounter = 1;
    }

    if(result.status == voxone::audio::WavHeaderStatus::Complete) {
        m_audioDataStart = m_wavHeaderParser.dataOffset();
        size_t resolvedDataSize = 0;
        if(m_streamType == ST_WEBFILE &&
           !voxone::audio::resolveWavDataSize(
               m_contentlength, m_audioDataStart,
               m_wavHeaderParser.dataSize(), resolvedDataSize)) {
            AUDIO_ERROR("WAV data chunk exceeds HTTP Content-Length");
            stopSong();
            return -1;
        }
        m_audioDataSize = m_streamType == ST_WEBFILE
            ? resolvedDataSize : m_wavHeaderParser.dataSize();
        AUDIO_INFO("Audio-Length: %u",
                   static_cast<unsigned>(m_audioDataSize));
        m_controlCounter = 100;
        eofHeader = true;
    }
    return static_cast<int>(result.consumed);
}
//---------------------------------------------------------------------------------------------------------------------
int Audio::read_FLAC_Header(uint8_t *data, size_t len) {
    static size_t headerSize;
    static size_t retvalue;
    static bool   f_lastMetaBlock;

    if(retvalue) {
        if(retvalue > len) { // if returnvalue > bufferfillsize
            if(len > InBuff.getMaxBlockSize()) len = InBuff.getMaxBlockSize();
            retvalue -= len; // and wait for more bufferdata
            return len;
        }
        else {
            size_t tmp = retvalue;
            retvalue = 0;
            return tmp;
        }
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_BEGIN) {  // init
        headerSize = 0;
        retvalue = 0;
        m_audioDataStart = 0;
        f_lastMetaBlock = false;
        m_controlCounter = FLAC_MAGIC;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_MAGIC) { /* check MAGIC STRING */
        if(specialIndexOf(data, "fLaC", 10) != 0) {
            log_e("Magic String 'fLaC' not found in header");
            stopSong();
            return -1;
        }
        m_controlCounter = FLAC_MBH;
        headerSize = 4;
        retvalue = 4;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_MBH) { /* METADATA_BLOCK_HEADER */
        uint8_t blockType = *data;
        if(!f_lastMetaBlock){
            if(blockType & 128) {f_lastMetaBlock = true;}
            blockType &= 127;
            if(blockType == 0) m_controlCounter = FLAC_SINFO;
            if(blockType == 1) m_controlCounter = FLAC_PADDING;
            if(blockType == 2) m_controlCounter = FLAC_APP;
            if(blockType == 3) m_controlCounter = FLAC_SEEK;
            if(blockType == 4) m_controlCounter = FLAC_VORBIS;
            if(blockType == 5) m_controlCounter = FLAC_CUESHEET;
            if(blockType == 6) m_controlCounter = FLAC_PICTURE;
            headerSize += 1;
            retvalue = 1;
            return 0;
        }
        m_controlCounter = FLAC_OKAY;
        eofHeader = true;
        m_audioDataStart = headerSize;
        m_audioDataSize = m_contentlength - m_audioDataStart;
        AUDIO_INFO("Audio-Length: %u", m_audioDataSize);
        retvalue = 0;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_SINFO) { /* Stream info block */
        size_t l = bigEndian(data, 3);
        vTaskDelay(2);
        m_flacMaxBlockSize = bigEndian(data + 5, 2);
        AUDIO_INFO("FLAC maxBlockSize: %u", m_flacMaxBlockSize);
        vTaskDelay(2);
        m_flacMaxFrameSize = bigEndian(data + 10, 3);
        if(m_flacMaxFrameSize){
            AUDIO_INFO("FLAC maxFrameSize: %lu",
                       static_cast<unsigned long>(m_flacMaxFrameSize));
        }
        else {
            AUDIO_INFO("FLAC maxFrameSize: N/A");
        }
        if(m_flacMaxFrameSize > InBuff.getMaxBlockSize()) {
            log_e("FLAC maxFrameSize too large!");
            stopSong();
            return -1;
        }
//        InBuff.changeMaxBlockSize(m_flacMaxFrameSize);
        vTaskDelay(2);
        uint32_t nextval = bigEndian(data + 13, 3);
        m_flacSampleRate = nextval >> 4;
        AUDIO_INFO("FLAC sampleRate: %lu", m_flacSampleRate);
        vTaskDelay(2);
        m_flacNumChannels = ((nextval & 0x06) >> 1) + 1;
        AUDIO_INFO("FLAC numChannels: %u", m_flacNumChannels);
        vTaskDelay(2);
        uint8_t bps = (nextval & 0x01) << 4;
        bps += (*(data +16) >> 4) + 1;
        m_flacBitsPerSample = bps;
        if((bps != 8) && (bps != 16)){
            log_e("bits per sample must be 8 or 16, is %i", bps);
            stopSong();
            return -1;
        }
        AUDIO_INFO("FLAC bitsPerSample: %u", m_flacBitsPerSample);
        m_flacTotalSamplesInStream = bigEndian(data + 17, 4);
        if(m_flacTotalSamplesInStream){
            AUDIO_INFO("total samples in stream: %lu", m_flacTotalSamplesInStream);
        }
        else{
            AUDIO_INFO("total samples in stream: N/A");
        }
        if(bps != 0 && m_flacTotalSamplesInStream) {
            AUDIO_INFO("audio file duration: %lu seconds", m_flacTotalSamplesInStream / m_flacSampleRate);
        }
        m_controlCounter = FLAC_MBH; // METADATA_BLOCK_HEADER
        retvalue = l + 3;
        headerSize += retvalue;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_PADDING) { /* PADDING */
        size_t l = bigEndian(data, 3);
        m_controlCounter = FLAC_MBH;
        retvalue = l + 3;
        headerSize += retvalue;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_APP) { /* APPLICATION */
        size_t l = bigEndian(data, 3);
        m_controlCounter = FLAC_MBH;
        retvalue = l + 3;
        headerSize += retvalue;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_SEEK) { /* SEEKTABLE */
        size_t l = bigEndian(data, 3);
        m_controlCounter = FLAC_MBH;
        retvalue = l + 3;
        headerSize += retvalue;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_VORBIS) { /* VORBIS COMMENT */                          // field names
        const char fn[7][12] = {"TITLE", "VERSION", "ALBUM", "TRACKNUMBER", "ARTIST", "PERFORMER", "GENRE"};
        int offset;
        size_t l = bigEndian(data, 3);

        for(int i = 0; i < 7; i++){
            offset = specialIndexOf(data, fn[i], len);
            if(offset >= 0){
                sprintf(chbuf, "%s: %s", fn[i], data + offset + strlen(fn[i]) + 1);
                chbuf[strlen(chbuf) - 1] = 0;
                for(int i=0; i<strlen(chbuf);i++){
                    if(chbuf[i] == 255) chbuf[i] = 0;
                }
                if(audio_id3data) audio_id3data(chbuf);
            }
        }
        m_controlCounter = FLAC_MBH;
        retvalue = l + 3;
        headerSize += retvalue;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_CUESHEET) { /* CUESHEET */
        size_t l = bigEndian(data, 3);
        m_controlCounter = FLAC_MBH;
        retvalue = l + 3;
        headerSize += retvalue;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == FLAC_PICTURE) { /* PICTURE */
        size_t l = bigEndian(data, 3);
        m_controlCounter = FLAC_MBH;
        retvalue = l + 3;
        headerSize += retvalue;
        return 0;
    }
    return 0;
}
//---------------------------------------------------------------------------------------------------------------------
int Audio::read_ID3_Header(uint8_t *data, size_t len) {

    static size_t id3Size;
    static size_t headerSize;
    static uint8_t ID3version;
    static int ehsz = 0;
    static char tag[5];
    static char frameid[5];
    static size_t framesize = 0;
    static bool compressed = false;
    static size_t v22FrameRemaining = 0;
    static char v22Preview[256];
    static size_t v22PreviewUsed = 0;
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 0){      /* read ID3 tag and ID3 header size */
        if(len < 10) return 0;      // wait: ID3 header incomplete
        m_controlCounter ++;
        ID3version = 0;
        headerSize = 0;
        ehsz = 0;
        v22FrameRemaining = 0;
        v22PreviewUsed = 0;
        if(specialIndexOf(data, "ID3", 4) != 0) { // ID3 not found
            AUDIO_INFO("file has no mp3 tag, skip metadata");
            m_audioDataSize = m_contentlength;
            AUDIO_INFO("Audio-Length: %u", m_audioDataSize);
            return -1; // error, no ID3 signature found
        }
        ID3version = *(data + 3);
        switch(ID3version){
            case 2:
                m_f_exthdr = false;
                break;
            case 3:
            case 4:
                m_f_exthdr = (*(data + 5) & 0x40); // bit6 extended header
                break;
        };
        id3Size = bigEndian(data + 6, 4, 7); //  ID3v2 size  4 * %0xxxxxxx (shift left seven times!!)
        id3Size += 10;

        // Every read from now may be unsync'd
        AUDIO_INFO("ID3 framesSize: %i", id3Size);

        AUDIO_INFO("ID3 version: 2.%i", ID3version);

        if(ID3version == 2){
            m_controlCounter = 10;
        }
        headerSize = id3Size;
        m_ID3Size = id3Size;
        headerSize -= 10;

        return 10;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 1){      // compute extended header size if exists
        if(m_f_exthdr && len < 4) return 0; // wait: extended header size incomplete
        m_controlCounter ++;
        if(m_f_exthdr) {
            AUDIO_INFO("ID3 extended header");
            ehsz =  bigEndian(data, 4);
            headerSize -= 4;
            ehsz -= 4;
            return 4;
        }
        else{
            AUDIO_INFO("ID3 normal frames");
            return 0;
        }
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 2){      // skip extended header if exists
        if(ehsz > 0 && len < static_cast<size_t>(ehsz > 256 ? 256 : ehsz)) return 0; // wait: never return more than len
        if(ehsz > 256) {
            ehsz -=256;
            headerSize -= 256;
            return 256;} // Throw it away
        else           {
            m_controlCounter ++;
            headerSize -= ehsz;
            return ehsz;} // Throw it away
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 3){      // read a ID3 frame, get the tag
        if(headerSize == 0){
            m_controlCounter = 99;
            return 0;
        }
        if(len < 4) return 0;       // wait: frame id incomplete
        m_controlCounter ++;
        frameid[0] = *(data + 0);
        frameid[1] = *(data + 1);
        frameid[2] = *(data + 2);
        frameid[3] = *(data + 3);
        frameid[4] = 0;
        for(uint8_t i = 0; i < 4; i++) tag[i] = frameid[i]; // tag = frameid

        headerSize -= 4;
        if(frameid[0] == 0 && frameid[1] == 0 && frameid[2] == 0 && frameid[3] == 0) {
            // We're in padding
            m_controlCounter = 98;  // all ID3 metadata processed
        }
        return 4;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 4){  // get the frame size
        if(len < 6 || ((*(data + 5) & 0x80) && len < 10)) return 0; // wait: size/flags(/decompsize) incomplete
        m_controlCounter = 6;

        if(ID3version == 4){
            framesize = bigEndian(data, 4, 7); // << 7
        }
        else {
            framesize = bigEndian(data, 4);  // << 8
        }
        headerSize -= 4;
        uint8_t flag = *(data + 4); // skip 1st flag
        (void) flag;
        headerSize--;
        compressed = (*(data + 5)) & 0x80; // Frame is compressed using [#ZLIB zlib] with 4 bytes for 'decompressed
                                           // size' appended to the frame header.
        headerSize--;
        uint32_t decompsize = 0;
        if(compressed){
            if(m_f_Log) log_i("iscompressed");
            decompsize = bigEndian(data + 6, 4);
            headerSize -= 4;
            (void) decompsize;
            if(m_f_Log) log_i("decompsize=%u", decompsize);
            return 6 + 4;
        }
        return 6;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 5){      // If the frame is larger than 256 bytes, skip the rest
        if(len < (framesize > 256 ? 256 : framesize)) return 0; // wait: never return more than len
        if(framesize > 256){
            framesize -= 256;
            headerSize -= 256;
            return 256;
        }
        else {
            m_controlCounter = 3; // check next frame
            headerSize -= framesize;
            return framesize;
        }
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 6){      // Read the value
        if(!startsWith(tag, "APIC") && len < (framesize > 255 ? 255 : framesize)) return 0; // wait: value incomplete
        m_controlCounter = 5;       // only read 256 bytes
        char value[256];
        char ch = len ? *(data + 0) : 0; // no read beyond len; unused when len == 0 (APIC or empty frame)
        // $00 – ISO-8859-1 (LATIN-1, Identical to ASCII for values smaller than 0x80).
        // $01 – UCS-2 encoded Unicode with BOM, in ID3v2.2 and ID3v2.3.
        // $02 – UTF-16BE encoded Unicode without BOM, in ID3v2.4.
        // $03 – UTF-8 encoded Unicode, in ID3v2.4.
        bool isUnicode = (ch==1) ? true : false;

        if(startsWith(tag, "APIC")) {
            isUnicode = false;
            return 0;
        }

        size_t fs = framesize;
        if(fs >255) fs = 255;
        for(int i=0; i<fs; i++){
            value[i] = *(data + i);
        }
        framesize -= fs;
        headerSize -= fs;
        value[fs] = 0;
        if(isUnicode && fs > 1) {
            unicode2utf8_bounded(value, fs, sizeof(value));   // convert unicode to utf-8, result fits in value
        }
        if(!isUnicode){
            uint16_t j = 0, k = 0;
            j = 0;
            k = 0;
            while(j < fs) {
                if(value[j] == 0x0A) value[j] = 0x20; // replace LF by space
                if(value[j] > 0x1F) {
                    value[k] = value[j];
                    k++;
                }
                j++;
            } //remove non printables
            if(k>0) value[k] = 0; else value[0] = 0; // new termination
        }
        showID3Tag(tag, value);
        return fs;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -

    // -- section V2.2 only , greater Vers above ----
    if(m_controlCounter == 10){ // frames in V2.2, 3bytes identifier, 3bytes size descriptor
        if(headerSize == 0) {
            m_controlCounter = 99;
            return 0;
        }
        if(headerSize < 6) {
            m_controlCounter = 98;
            return 0;
        }
        if(len < 6) return 0;
        frameid[0] = *(data + 0);
        frameid[1] = *(data + 1);
        frameid[2] = *(data + 2);
        frameid[3] = 0;
        for(uint8_t i = 0; i < 4; i++) tag[i] = frameid[i]; // tag = frameid
        v22FrameRemaining = bigEndian(data + 3, 3);
        if(v22FrameRemaining > headerSize - 6) {
            m_controlCounter = 98; // malformed frame: skip only the remaining tag bytes
            return 0;
        }
        headerSize -= 6;
        v22PreviewUsed = 0;
        m_controlCounter = v22FrameRemaining == 0 ? 98 : 11;
        return 6;
    }
    if(m_controlCounter == 11){ // consume a V2.2 frame over successive buffer fills
        const size_t consumed = std::min(v22FrameRemaining, len);
        if(consumed == 0) return 0;
        const size_t previewBytes = std::min(consumed, sizeof(v22Preview) - 1 - v22PreviewUsed);
        memcpy(v22Preview + v22PreviewUsed, data, previewBytes);
        v22PreviewUsed += previewBytes;
        v22FrameRemaining -= consumed;
        headerSize -= consumed;
        if(v22FrameRemaining == 0) {
            v22Preview[v22PreviewUsed] = 0;
            chbuf[0] = 0;
            showID3Tag(tag, v22PreviewUsed > 0 ? v22Preview + 1 : v22Preview);
            m_controlCounter = 10;
        }
        return consumed;
    }
    // -- end section V2.2 -----------

    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 98){ // skip all ID3 metadata (mostly spaces)
        if(len < (headerSize > 256 ? 256 : headerSize)) return 0; // wait: never return more than len
        if(headerSize > 256) {
            headerSize -=256;
            return 256;
        } // Throw it away
        else           {
            m_controlCounter = 99;
            return headerSize;
        } // Throw it away
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == 99){ //  exist another ID3tag?
        if(len < 3) return 0;       // wait: next-tag signature incomplete (side effects below run once)
        m_audioDataStart += id3Size;
        vTaskDelay(30);
        if((*(data + 0) == 'I') && (*(data + 1) == 'D') && (*(data + 2) == '3')) {
            m_controlCounter = 0;
            return 0;
        }
        else {
            m_controlCounter = 100; // ok
            eofHeader = true;
            m_audioDataSize = m_contentlength - m_audioDataStart;
            AUDIO_INFO("Audio-Length: %u", m_audioDataSize);
            return 0;
        }
    }
    return 0;
}
//---------------------------------------------------------------------------------------------------------------------
int Audio::read_M4A_Header(uint8_t *data, size_t len) {
/*
       ftyp
         | - moov  -> trak -> ... -> mp4a contains raw block parameters
         |    L... -> ilst  contains artist, composer ....
       free (optional)
         |
       mdat contains the audio data                                                      */


    static size_t headerSize = 0;
    static size_t retvalue = 0;
    static size_t atomsize = 0;

    if(retvalue) {
        if(retvalue > len) { // if returnvalue > bufferfillsize
            if(len > InBuff.getMaxBlockSize()) len = InBuff.getMaxBlockSize();
            retvalue -= len; // and wait for more bufferdata
            return len;
        }
        else {
            size_t tmp = retvalue;
            retvalue = 0;
            return tmp;
        }
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == M4A_BEGIN) {  // init
        headerSize = 0;
        retvalue = 0;
        atomsize = 0;
        m_controlCounter = M4A_FTYP;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == M4A_FTYP) { /* check_m4a_file */
        atomsize = bigEndian(data, 4); // length of first atom
        if(specialIndexOf(data, "ftyp", 10) != 4) {
            log_e("atom 'type' not found in header");
            stopSong();
            return -1;
        }
        int m4a  = specialIndexOf(data, "M4A ", 20);
        int isom = specialIndexOf(data, "isom", 20);

        if((m4a !=8) && (isom != 8)){
            log_e("subtype 'MA4 ' or 'isom' expected, but found '%s '", (data + 8));
            stopSong();
            return -1;
        }

        m_controlCounter = M4A_CHK;
        retvalue = atomsize;
        headerSize = atomsize;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == M4A_CHK) { /* check  Tag */
        atomsize = bigEndian(data, 4); // length of this atom
        if(specialIndexOf(data, "moov", 10) == 4) {
            m_controlCounter = M4A_MOOV;
            return 0;
        }
        else if(specialIndexOf(data, "free", 10) == 4) {
            retvalue = atomsize;
            headerSize += atomsize;
            return 0;
        }
        else if(specialIndexOf(data, "mdat", 10) == 4) {
            m_controlCounter = M4A_MDAT;
            return 0;
        }
        else {
            char atomName[5];
            (void)atomName;
            atomName[0] = *data;
            atomName[1] = *(data + 1);
            atomName[2] = *(data + 2);
            atomName[3] = *(data + 3);
            atomName[4] = 0;

            if(m_f_Log) log_i("atom %s found", atomName);

            retvalue = atomsize;
            headerSize += atomsize;
            return 0;
        }
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == M4A_MOOV) {  // moov
        // we are looking for track and ilst
        if(specialIndexOf(data, "trak", len) > 0){
            int offset = specialIndexOf(data, "trak", len);
            retvalue = offset;
            atomsize -= offset;
            headerSize += offset;
            m_controlCounter = M4A_TRAK;
            return 0;
        }
        if(specialIndexOf(data, "ilst", len) > 0){
            int offset = specialIndexOf(data, "ilst", len);
            retvalue = offset;
            atomsize -= offset;
            headerSize += offset;
            m_controlCounter = M4A_ILST;
            return 0;

        }
        if (atomsize > len -10){atomsize -= (len -10); headerSize += (len -10); retvalue = (len -10);}
        else {m_controlCounter = M4A_CHK; retvalue = atomsize; headerSize += atomsize;}
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == M4A_TRAK) {  // trak
        if(specialIndexOf(data, "esds", len) > 0){
            int esds = specialIndexOf(data, "esds", len); // Packaging/Encapsulation And Setup Data
            uint8_t *pos = data + esds;
            uint8_t len_of_OD  = *(pos + 12); // length of this OD (which includes the next 2 tags)
            (void)len_of_OD;
            uint8_t len_of_ESD = *(pos + 20); // length of this Elementary Stream Descriptor
            (void)len_of_ESD;
            uint8_t audioType  = *(pos + 21);

            if     (audioType == 0x40) {AUDIO_INFO("AudioType: MPEG4 / Audio");} // ObjectTypeIndication
            else if(audioType == 0x66) {AUDIO_INFO("AudioType: MPEG2 / Audio");}
            else if(audioType == 0x69) {AUDIO_INFO("AudioType: MPEG2 / Audio Part 3");} // Backward Compatible Audio
            else if(audioType == 0x6B) {AUDIO_INFO("AudioType: MPEG1 / Audio");}
            else                       {AUDIO_INFO("unknown Audio Type %x", audioType);}

            uint8_t streamType = *(pos + 22);
            streamType = streamType >> 2;  // 6 bits
            if(streamType!= 5) { log_e("Streamtype is not audio!"); }

            uint32_t maxBr = bigEndian(pos + 26, 4); // max bitrate
            AUDIO_INFO("max bitrate: %lu", maxBr);

            uint32_t avrBr = bigEndian(pos + 30, 4); // avg bitrate
            AUDIO_INFO("avr bitrate: %lu", avrBr);

            uint16_t ASC   = bigEndian(pos + 39, 2);

            uint8_t objectType = ASC >> 11; // first 5 bits

            if     (objectType == 1) {AUDIO_INFO("AudioObjectType: AAC Main");} // Audio Object Types
            else if(objectType == 2) {AUDIO_INFO("AudioObjectType: AAC Low Complexity");}
            else if(objectType == 3) {AUDIO_INFO("AudioObjectType: AAC Scalable Sample Rate");}
            else if(objectType == 4) {AUDIO_INFO("AudioObjectType: AAC Long Term Prediction");}
            else if(objectType == 5) {AUDIO_INFO("AudioObjectType: AAC Spectral Band Replication");}
            else if(objectType == 6) {AUDIO_INFO("AudioObjectType: AAC Scalable");}
            else                     {AUDIO_INFO("unknown Audio Type %x", audioType);}

            const uint32_t samplingFrequencies[13] = {
                    96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350
            };
            uint8_t sRate = (ASC & 0x0600) >> 7; // next 4 bits Sampling Frequencies
            AUDIO_INFO("Sampling Frequency: %lu",samplingFrequencies[sRate]);

            uint8_t chConfig = (ASC & 0x78) >> 3;  // next 4 bits
            if(chConfig == 0) AUDIO_INFO("Channel Configurations: AOT Specifc Config");
            if(chConfig == 1) AUDIO_INFO("Channel Configurations: front-center");
            if(chConfig == 2) AUDIO_INFO("Channel Configurations: front-left, front-right");
            if(chConfig >  2) { log_e("Channel Configurations with more than 2 channels is not allowed!"); }

            uint8_t frameLengthFlag     = (ASC & 0x04);
            uint8_t dependsOnCoreCoder  = (ASC & 0x02);
            (void)dependsOnCoreCoder;
            uint8_t extensionFlag       = (ASC & 0x01);
            (void)extensionFlag;

            if(frameLengthFlag == 0) AUDIO_INFO("AAC FrameLength: 1024 bytes");
            if(frameLengthFlag == 1) AUDIO_INFO("AAC FrameLength: 960 bytes");
        }
        if(specialIndexOf(data, "mp4a", len) > 0){
            int offset = specialIndexOf(data, "mp4a", len);
            int channel = bigEndian(data + offset + 20, 2); // audio parameter must be set before starting
            int bps     = bigEndian(data + offset + 22, 2); // the aac decoder. There are RAW blocks only in m4a
            int srate   = bigEndian(data + offset + 26, 4); //
            setBitsPerSample(bps);
            setChannels(channel);
            setSampleRate(srate);
            setBitrate(bps * channel * srate);
            AUDIO_INFO("ch; %i, bps: %i, sr: %i", channel, bps, srate);
        }
        m_controlCounter = M4A_MOOV;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == M4A_ILST) {  // ilst
        const char info[12][6] = { "nam\0", "ART\0", "alb\0", "too\0",  "cmt\0",  "wrt\0",
                                   "tmpo\0", "trkn\0","day\0", "cpil\0", "aART\0", "gen\0"};
        int offset;
        for(int i=0; i < 12; i++){
            offset = specialIndexOf(data, info[i], len, true);  // seek info[] with '\0'
            if(offset>0) {
                offset += 19; if(*(data + offset) == 0) offset ++;
                char value[256];
                size_t tmp = strlen((const char*)data + offset);
                if(tmp > 254) tmp = 254;
                memcpy(value, (data + offset), tmp);
                value[tmp] = 0;
                chbuf[0] = 0;
                if(i == 0)  sprintf(chbuf, "Title: %s", value);
                if(i == 1)  sprintf(chbuf, "Artist: %s", value);
                if(i == 2)  sprintf(chbuf, "Album: %s", value);
                if(i == 3)  sprintf(chbuf, "Encoder: %s", value);
                if(i == 4)  sprintf(chbuf, "Comment: %s", value);
                if(i == 5)  sprintf(chbuf, "Composer: %s", value);
                if(i == 6)  sprintf(chbuf, "BPM: %s", value);
                if(i == 7)  sprintf(chbuf, "Track Number: %s", value);
                if(i == 8)  sprintf(chbuf, "Year: %s", value);
                if(i == 9)  sprintf(chbuf, "Compile: %s", value);
                if(i == 10) sprintf(chbuf, "Album Artist: %s", value);
                if(i == 11) sprintf(chbuf, "Types of: %s", value);
                if(chbuf[0] != 0) {
                    if(audio_id3data) audio_id3data(chbuf);
                }
            }
        }
        m_controlCounter = M4A_MOOV;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter == M4A_MDAT) {  // mdat
        m_audioDataSize = bigEndian(data, 4) -8; // length of this atom - strlen(M4A_MDAT)
        AUDIO_INFO( "Audio-Length: %u",m_audioDataSize);
        retvalue = 8;
        headerSize += 8;
        m_controlCounter = M4A_AMRDY;  // last step before starting the audio
        return 0;
    }

    if(m_controlCounter == M4A_AMRDY){ // almost ready
        m_audioDataStart = headerSize;
//        m_contentlength = headerSize + m_audioDataSize; // after this mdat atom there may be other atoms
        m_controlCounter = M4A_OKAY; // that's all
        eofHeader = true;
        return 0;
    }
    // this section should never be reached
    log_e("error");
    return 0;
}
//---------------------------------------------------------------------------------------------------------------------
size_t Audio::process_m3u8_ID3_Header(uint8_t* packet){
    uint8_t         ID3version;
    size_t          id3Size;
    bool            m_f_exthdr = false;
    static uint64_t last_timestamp;  // remember the last timestamp
    static uint32_t lastSampleRate;
    uint64_t        current_timestamp = 0;
    uint32_t        newSampleRate = 0;
    (void)last_timestamp; (void)lastSampleRate; (void)current_timestamp; (void)newSampleRate;
    if(specialIndexOf(packet, "ID3", 4) != 0) { // ID3 not found
        if(m_f_Log) log_i("m3u8 file has no mp3 tag");
        return 0; // error, no ID3 signature found
    }
    ID3version = *(packet + 3);
    switch(ID3version){
            case 2:
                m_f_exthdr = false;
                break;
            case 3:
            case 4:
                m_f_exthdr = (*(packet + 5) & 0x40); // bit6 extended header
                break;
    };
    id3Size = bigEndian(&packet[6], 4, 7); //  ID3v2 size  4 * %0xxxxxxx (shift left seven times!!)
    id3Size += 10;
    if(m_f_Log) log_i("ID3 framesSize: %i", id3Size);
    if(m_f_Log) log_i("ID3 version: 2.%i", ID3version);

    if(m_f_exthdr) {
        log_e("ID3 extended header in m3u8 files not supported");
        return 0;
    }
    if(m_f_Log) log_i("ID3 normal frames");

    if(specialIndexOf(&packet[10], "PRIV", 5) != 0) { // tag PRIV not found
        log_e("tag PRIV in m3u8 Id3 Header not found");
        return 0;
    }
    // if tag PRIV exists assume content is "com.apple.streaming.transportStreamTimestamp"
    // a time stamp is expected in the header.

    current_timestamp = (double)bigEndian(&packet[69], 4) / 90000; // seconds

    return id3Size;
}
//---------------------------------------------------------------------------------------------------------------------
uint32_t Audio::stopSong() {
    if(m_audioTaskMutex) xSemaphoreTakeRecursive(m_audioTaskMutex, portMAX_DELAY);
    cancelPendingConnection();
    m_f_running = false;
    m_decodedSampleRate.store(0, std::memory_order_release);
    m_decodedBitRate.store(0, std::memory_order_release);
    m_decodedCodec.store(static_cast<uint8_t>(DecodedAudioCodec::None),
                         std::memory_order_release);
    m_pcmFramesWritten.store(0, std::memory_order_release);
    m_pcmBytesWritten.store(0, std::memory_order_release);
    m_pcmSamplesWritten.store(0, std::memory_order_release);
    m_pcmResumeBaseSamples.store(0, std::memory_order_release);
    m_pcmResumeRemaining.store(0, std::memory_order_release);
    m_pcmResumeRate = 0;
    m_audioDecodeReady = false;
    cancelPcmOutput();
    memset(m_outBuff, 0, sizeof(m_outBuff));     //Clear OutputBuffer
    if (radioCanUseI2S()) {
        voxone::i2s_output::Guard outputGuard(kI2SOutputLockWait);
        if(outputGuard && radioCanUseI2S())
            i2s_zero_dma_buffer((i2s_port_t) m_i2s_num);
    }
    if(m_audioTaskMutex) xSemaphoreGiveRecursive(m_audioTaskMutex);
    return 0;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::playI2Sremains() { // returns true if all dma_buffs flushed
    if (!radioCanUseI2S()) return;
    // EOF can drain from loopTask; serialize it with the AudioTask consumer.
    // Same lock order as decoding: audioTaskMutex -> I2S output guard.
    if(m_audioTaskMutex) xSemaphoreTakeRecursive(m_audioTaskMutex, portMAX_DELAY);
    if(!getSampleRate()) setSampleRate(96000);
    if(!getChannels()) setChannels(2);
    if(getBitsPerSample() > 8) memset(m_outBuff,   0, sizeof(m_outBuff));     //Clear OutputBuffer (signed)
    else                       memset(m_outBuff, 128, sizeof(m_outBuff));     //Clear OutputBuffer (unsigned, PCM 8u)

    m_validSamples = m_i2s_config.dma_buf_len;
    while(m_validSamples) {
        playChunk();
    }
    if(m_audioTaskMutex) xSemaphoreGiveRecursive(m_audioTaskMutex);
    return;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::playChunk() {
    // If we've got data, try and pump it out..
    if(connectionStopRequested() || !radioCanUseI2S()) {
        m_validSamples = 0;
        m_curSample = 0;
        return false;
    }
    voxone::i2s_output::Guard outputGuard(kI2SOutputLockWait);
    if(!outputGuard || connectionStopRequested() || !radioCanUseI2S()) {
        m_validSamples = 0;
        m_curSample = 0;
        return false;
    }
    applyPendingAudioParameters();
    int16_t sample[2];
    if(getBitsPerSample() == 8) {
        if(getChannels() == 1) {
            while(m_validSamples) {
                uint8_t x =  m_outBuff[m_curSample] & 0x00FF;
                uint8_t y = (m_outBuff[m_curSample] & 0xFF00) >> 8;
                sample[LEFTCHANNEL]  = x;
                sample[RIGHTCHANNEL] = x;
                while(1) {
                    if(playSample(sample)) break;
                } // Can't send?
                sample[LEFTCHANNEL]  = y;
                sample[RIGHTCHANNEL] = y;
                while(1) {
                    if(playSample(sample)) break;
                } // Can't send?
                m_validSamples--;
                m_curSample++;
            }
        }
        if(getChannels() == 2) {
            while(m_validSamples) {
                uint8_t x =  m_outBuff[m_curSample] & 0x00FF;
                uint8_t y = (m_outBuff[m_curSample] & 0xFF00) >> 8;
                if(!m_f_forceMono) { // stereo mode
                    sample[LEFTCHANNEL]  = x;
                    sample[RIGHTCHANNEL] = y;
                }
                else { // force mono
                    uint8_t xy = (x + y) / 2;
                    sample[LEFTCHANNEL]  = xy;
                    sample[RIGHTCHANNEL] = xy;
                }
                while(1) {
                    if(playSample(sample)) break;
                } // Can't send?
                m_validSamples--;
                m_curSample++;
            }
        }
        m_curSample = 0;
        return true;
    }
    if(getBitsPerSample() == 16) {
        if(getChannels() == 1) {
            while(m_validSamples) {
                sample[LEFTCHANNEL]  = m_outBuff[m_curSample];
                sample[RIGHTCHANNEL] = m_outBuff[m_curSample];
                if(!playSample(sample)) {
                    log_e("can't send");
                    return false;
                } // Can't send
                m_validSamples--;
                m_curSample++;
            }
        }
        if(getChannels() == 2) {
            while(m_validSamples) {
                if(!m_f_forceMono) { // stereo mode
                    sample[LEFTCHANNEL]  = m_outBuff[m_curSample * 2];
                    sample[RIGHTCHANNEL] = m_outBuff[m_curSample * 2 + 1];
                }
                else { // mono mode, #100
                    int16_t xy = (m_outBuff[m_curSample * 2] + m_outBuff[m_curSample * 2 + 1]) / 2;
                    sample[LEFTCHANNEL] = xy;
                    sample[RIGHTCHANNEL] = xy;
                }
                if(!playSample(sample)) {
                    log_e("can't send");
                    return false;
                }
                m_validSamples--;
                m_curSample++;
            }
        }
        m_curSample = 0;
        return true;
    }
    log_e("BitsPer Sample must be 8 or 16!");
    m_validSamples = 0;
    stopSong();
    return false;
}

// Shared PCM metering: the legacy cnt0 cascade missed its sample counter.
void Audio::_computeVUlevel(int16_t sample[2]) {
  const bool configured = voxone::vu::localPcmVuActive(
      config.audioVuMeterEnabled(), voxone::vu::fixedM0Ssd1322Vu());
#if defined(VOXONE_PROFILE_L0) && VOXONE_PROFILE_L0
  // Spectrum can be selected while the optional legacy VU widget is off.
  (void)configured;
#else
  if (!configured) return;
#endif
  // Replaces the broken cnt0 cascade with a rate-aware 30 ms PCM window.
  static uint16_t sampleInWindow = 0;
  static uint16_t window = 0;
  if (!window) window = voxone::audio_visual::windowFramesForRate(getSampleRate());
  const bool boundary = ++sampleInWindow >= window;
  const uint32_t now = boundary ? millis() : 0;
  if (boundary) sampleInWindow = 0;
  voxone::audio_visual::tap(voxone::audio_visual::Stream::Local).push(
      sample[LEFTCHANNEL], sample[RIGHTCHANNEL], now, window);
  if (boundary)
    window = voxone::audio_visual::windowFramesForRate(getSampleRate());
}

uint16_t Audio::get_VUlevel(uint16_t dimension){
  if (dimension > 100) dimension = 100;
  uint16_t left = 0, right = 0;
  if (!voxone::audio_visual::tap(voxone::audio_visual::Stream::Local)
           .peak(millis(), left, right))
    return static_cast<uint16_t>((dimension << 8) | dimension);
  const uint8_t scaledLeft = static_cast<uint8_t>(
      voxone::audio_visual::normalizePeak(
          left, voxone::audio_visual::kLocalPcmFullScale) * dimension / 100);
  const uint8_t scaledRight = static_cast<uint8_t>(
      voxone::audio_visual::normalizePeak(
          right, voxone::audio_visual::kLocalPcmFullScale) * dimension / 100);
  return static_cast<uint16_t>(((dimension - scaledLeft) << 8) |
                               (dimension - scaledRight));
}
//---------------------------------------------------------------------------------------------------------------------

void Audio::loop() {
    if(!m_f_running) {
      vuLeft=0; vuRight=0;
      vTaskDelay(2);
      return;
    }
    if(m_playlistFormat != FORMAT_M3U8){ // normal process
        switch(getDatamode()){
            case HTTP_RESPONSE_HEADER:
                parseHttpResponseHeader();
                break;
            case AUDIO_PLAYLISTINIT:
                readPlayListData();
                break;
            case AUDIO_PLAYLISTDATA:
                if(m_playlistFormat == FORMAT_M3U)  followResolutionUrl(parsePlaylist_M3U(), "M3U");
                if(m_playlistFormat == FORMAT_PLS)  followResolutionUrl(parsePlaylist_PLS(), "PLS");
                if(m_playlistFormat == FORMAT_ASX)  followResolutionUrl(parsePlaylist_ASX(), "ASX");
                break;
            case AUDIO_DATA:
                if(m_streamType == ST_WEBSTREAM) processWebStream();
                if(m_streamType == ST_WEBFILE)   processWebFile();
                break;
        }
    }
    else { // m3u8 datastream only
        static bool f_noNewHost = false;
        static int32_t remaintime, timestamp1, timestamp2; // m3u8 time management
        const char* host;

        switch(getDatamode()){
            case HTTP_RESPONSE_HEADER:
                parseHttpResponseHeader();
                m_codec = CODEC_AAC;
                break;
            case AUDIO_PLAYLISTINIT:
                readPlayListData();
                break;
            case AUDIO_PLAYLISTDATA:
                host = parsePlaylist_M3U8();
                m_f_m3u8data = true;
                if(host){
                    f_noNewHost = false;
                    timestamp1 = millis();
                    httpPrint(host);
                }
                else {
                    f_noNewHost = true;
                    timestamp2 = millis() + remaintime;
                    setDatamode(AUDIO_DATA); //fake datamode, we have no new audiosequence yet, so let audio run
                }
                break;
            case AUDIO_DATA:
                if(m_f_ts) processWebStreamTS(!f_noNewHost);  // aac or aacp with ts packets
                else       processWebStreamHLS(!f_noNewHost); // aac or aacp normal stream
                if(f_noNewHost){
                    m_f_continue = false;
                    if(static_cast<int32_t>(millis() - timestamp2) >= 0) {
                        httpPrint(m_lastHost);
                        remaintime = 1000;
                    }
                }
                else{
                    if(m_f_continue){ // processWebStream() needs more data
                        remaintime = (int32_t)(m_m3u8_targetDuration * 1000) - (millis() - timestamp1);
                    //    if(m_m3u8_targetDuration < 10) remaintime += 1000;
                        m_f_continue = false;
                        setDatamode(AUDIO_PLAYLISTDATA);
                    }
                }
                break;
        }
    }
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::readPlayListData() {

    if(getDatamode() != AUDIO_PLAYLISTINIT) return false;
    if(_client->available() == 0) return false;

    uint32_t chunksize = 0; uint8_t readedBytes = 0;
    if(m_f_chunked) chunksize = chunkedDataTransfer(&readedBytes);

    // reads the content of the playlist and stores it in the vector m_contentlength
    // m_contentlength is a table of pointers to the lines
    char pl[512]; // playlistLine
    uint32_t ctl  = 0;
    int lines = 0;
    // delete all memory in m_playlistContent
    if(!audioPsramFound()){log_e("m3u8 playlists requires PSRAM enabled!");}
    vector_clear_and_shrink(m_playlistContent);
    while(true){  // outer while

        uint32_t ctime = millis();
        uint32_t timeout = 2000; // ms

        while(true) { // inner while
            uint16_t pos = 0;
            while(_client->available()){ // super inner while :-))
                pl[pos] = readClient();
                ctl++;
                if(pl[pos] == '\n') {pl[pos] = '\0'; pos++; break;}
            //    if(pl[pos] == '&' ) {pl[pos] = '\0'; pos++; break;}
                if(pl[pos] == '\r') {pl[pos] = '\0'; pos++; continue;;}
                pos++;
                if(pos == 511){ pos--; continue;}
                if(pos == 510) {pl[pos] = '\0';}
                if(ctl == chunksize) {pl[pos] = '\0'; break;}
                if(ctl == m_contentlength) {pl[pos] = '\0'; break;}
            }
            if(ctl == chunksize) break;
            if(ctl == m_contentlength) break;
            if(pos) {pl[pos] = '\0'; break;}

            if(ctime + timeout < millis()) {
                log_e("timeout");
                for(int i = 0; i<m_playlistContent.size(); i++) log_e("pl%i = %s", i, m_playlistContent[i]);
                goto exit;}
        } // inner while

        if(startsWith(pl, "<!DOCTYPE")) {AUDIO_INFO("url is a webpage!"); goto exit;}
        if(startsWith(pl, "<html"))     {AUDIO_INFO("url is a webpage!"); goto exit;}
        if(strlen(pl) > 0) {
            voxone::radio::OwnedCString playlistLine;
            if(!playlistLine.assign(pl))
                return resolutionError("out of memory storing playlist");
            m_playlistContent.push_back(playlistLine.get());
            playlistLine.release();
        }
        if(m_playlistContent.size() == 100){
            if(m_f_Log) log_i("the maximum number of lines in the playlist has been reached");
            break;
        }
        // termination conditions
        // 1. The http response header returns a value for contentLength -> read chars until contentLength is reached
        // 2. no contentLength, but Transfer-Encoding:chunked -> compute chunksize and read until chunksize is reached
        // 3. no chunksize and no contentlengt, but Connection: close -> read all available chars
        if(ctl == m_contentlength){while(_client->available()) readClient(); break;} // read '\n\n' if exists
        if(ctl == chunksize)      {while(_client->available()) readClient(); break;}
        if(!_client->connected() && _client->available() == 0) break;

    } // outer while
    lines = m_playlistContent.size();
    for (int i = 0; i < lines ; i++) { // print all string in first vector of 'arr'
        if(m_f_Log) log_i("pl=%i \"%s\"", i, m_playlistContent[i]);
    }
    setDatamode(AUDIO_PLAYLISTDATA);
    return true;

    exit:
        vector_clear_and_shrink(m_playlistContent);
        m_f_running = false;
        setDatamode(AUDIO_NONE);
    return false;
}
//----------------------------------------------------------------------------------------------------------------------
const char* Audio::parsePlaylist_M3U(){
    uint8_t lines = m_playlistContent.size();
    int pos = 0;
    char selected[voxone::radio::kMaxResolvedUrlLength] = {};

    for(int i= 0; i < lines; i++){
        if(indexOf(m_playlistContent[i], "#EXTINF:") >= 0) {            // Info?
            pos = indexOf(m_playlistContent[i], ",");                   // Comma in this line?
            if(pos > 0) {
                // Show artist and title if present in metadata
                AUDIO_INFO(m_playlistContent[i] + pos + 1);
            }
            continue;
        }
        if(voxone::radio::parseM3uEntry(m_playlistContent[i], m_lastHost,
                                        selected, sizeof(selected)) ==
           voxone::radio::UrlResolutionResult::Ok) {
            AUDIO_INFO("Entry in playlist found: %s", selected);
            break;
        }
    }
    if(m_playlistBuff) {free(m_playlistBuff); m_playlistBuff = NULL;}
    if(selected[0]) m_playlistBuff = strdup(selected);
    vector_clear_and_shrink(m_playlistContent);
    return m_playlistBuff;
}
//----------------------------------------------------------------------------------------------------------------------
const char* Audio::parsePlaylist_PLS(){
    uint8_t lines = m_playlistContent.size();
    bool sawHeader = false;
    uint16_t selectedNumber = UINT16_MAX;
    char selected[voxone::radio::kMaxResolvedUrlLength] = {};

    for(int i= 0; i < lines; i++){
        char* line = m_playlistContent[i];
        while(*line && isspace(static_cast<unsigned char>(*line))) ++line;
        if(!strcmp(line, "[playlist]")) sawHeader = true;
        char candidate[voxone::radio::kMaxResolvedUrlLength];
        uint16_t candidateNumber = 0;
        if(voxone::radio::parsePlsEntry(m_playlistContent[i], m_lastHost,
                                        &candidateNumber, candidate,
                                        sizeof(candidate)) ==
               voxone::radio::UrlResolutionResult::Ok &&
           candidateNumber < selectedNumber) {
            selectedNumber = candidateNumber;
            strcpy(selected, candidate);
        }
        if(startsWith(m_playlistContent[i], "Title1")) {                // Title1=Antenne Tirol
            const char* plsStationName = (m_playlistContent[i] + 7);
            if(audio_showstation) audio_showstation(plsStationName);
            AUDIO_INFO("StationName: \"%s\"", plsStationName);
            continue;
        }
        if(startsWith(m_playlistContent[i], "Length1")){
            continue;
        }
        if(indexOf(m_playlistContent[i], "Invalid username") >= 0){     // Unable to access account:
            selected[0] = '\0';                                        // Invalid username or password
            break;
        }
    }
    if(!sawHeader) selected[0] = '\0';
    if(m_playlistBuff) {free(m_playlistBuff); m_playlistBuff = NULL;}
    if(selected[0]) {
        AUDIO_INFO("Entry File%u in playlist found: %s", selectedNumber, selected);
        m_playlistBuff = strdup(selected);
    }
    vector_clear_and_shrink(m_playlistContent);
    return m_playlistBuff;
}
//----------------------------------------------------------------------------------------------------------------------
const char* Audio::parsePlaylist_ASX(){                             // Advanced Stream Redirector
    uint8_t lines = m_playlistContent.size();
    bool f_entry = false;
    int pos = 0;
    char* host = nullptr;

    for(int i= 0; i < lines; i++){
        int p1 = indexOf(m_playlistContent[i], "<", 0);
        int p2 = indexOf(m_playlistContent[i], ">", 1);
        if(p1 >= 0 && p2 > p1){                                     // #196 set all between "< ...> to lowercase
            for(uint8_t j = p1; j < p2; j++){
                m_playlistContent[i][j] = toLowerCase(m_playlistContent[i][j]);
            }
        }
        if(indexOf(m_playlistContent[i], "<entry>") >= 0) f_entry = true; // found entry tag (returns -1 if not found)
        if(f_entry) {
            if(indexOf(m_playlistContent[i], "ref href") > 0) {     //  <ref href="http://87.98.217.63:24112/stream" />
                pos = indexOf(m_playlistContent[i], "http", 0);
                if(pos > 0) {
                    host = (m_playlistContent[i] + pos);            // http://87.98.217.63:24112/stream" />
                    int pos1 = indexOf(host, "\"", 0);              // http://87.98.217.63:24112/stream
                    if(pos1 > 0) host[pos1] = '\0';                 // Now we have an URL for a stream in host.
                }
            }
        }
        pos = indexOf(m_playlistContent[i], "<title>", 0);
        if(pos >= 0) {
            char* plsStationName = (m_playlistContent[i] + pos + 7);            // remove <Title>
            pos = indexOf(plsStationName, "</", 0);
            if(pos >= 0){
                *(plsStationName +pos) = 0;                                     // remove </Title>
            }
            if(audio_showstation) audio_showstation(plsStationName);
            AUDIO_INFO("StationName: \"%s\"", plsStationName);
        }

        if(indexOf(m_playlistContent[i], "http") == 0 && !f_entry) {            //url only in asx
            host = m_playlistContent[i];
        }
    }
    return host;
}
//----------------------------------------------------------------------------------------------------------------------
const char* Audio::parsePlaylist_M3U8(){
    uint8_t lines = m_playlistContent.size();
    bool f_begin = false;
    uint8_t occurence = 0;
    if(lines){
        for(int i= 0; i < lines; i++){
            if(strlen(m_playlistContent[i]) == 0) continue;                    // empty line
            if(startsWith(m_playlistContent[i], "#EXTM3U")){                  // what we expected
                f_begin      = true;
                continue;
            }
            if(!f_begin) continue;

            // example: redirection
            // #EXTM3U
            // #EXT-X-STREAM-INF:BANDWIDTH=22050,CODECS="mp4a.40.2"
            // http://ample.revma.ihrhls.com/zc7729/63_sdtszizjcjbz02/playlist.m3u8
            if(startsWith(m_playlistContent[i],"#EXT-X-STREAM-INF:")){
                if(occurence > 0) break; // no more than one #EXT-X-STREAM-INF: (can have different BANDWIDTH)
                occurence++;
                if(i + 1 >= lines) {
                    resolutionError("HLS variant is missing its URL");
                    return NULL;
                }
                if(!endsWith(m_playlistContent[i+1], "m3u8")){ // we have a new m3u8 playlist, skip to next line
                    int pos = indexOf(m_playlistContent[i], "CODECS=\"mp4a", 18);
                    // 'mp4a.40.01' AAC Main
                    // 'mp4a.40.02' AAC LC (Low Complexity)
                    // 'mp4a.40.03' AAC SSR (Scalable Sampling Rate) ??
                    // 'mp4a.40.03' AAC LTP (Long Term Prediction) ??
                    // 'mp4a.40.03' SBR (Spectral Band Replication)
                    if(pos < 0){ // not found
                        int pos1 = indexOf(m_playlistContent[i], "CODECS=", 18);
                        if(pos1 < 0) pos1 = 0;
                        log_e("codec %s in m3u8 playlist not supported", m_playlistContent[i] + pos1);
                        resolutionError("unsupported codec in HLS playlist");
                        return NULL;
                    }
                }
                i++;                                                    // next line

                char resolvedUrl[sizeof(m_lastHost)];
                const auto result = voxone::radio::resolveHlsUrl(
                    m_lastHost, m_playlistContent[i], resolvedUrl,
                    sizeof(resolvedUrl));
                if(result != voxone::radio::UrlResolutionResult::Ok) {
                    resolutionError(
                        result == voxone::radio::UrlResolutionResult::TooLong
                            ? "HLS variant URL is too long"
                            : "invalid HLS variant URL");
                    return NULL;
                }
                voxone::radio::OwnedCString redirectUrl;
                if(!redirectUrl.assign(resolvedUrl)) {
                    resolutionError("out of memory storing HLS variant URL");
                    return NULL;
                }
                if(m_playlistContent[i]){free(m_playlistContent[i]); m_playlistContent[i] = NULL;}
                m_playlistContent[i] = redirectUrl.release();
                strlcpy(m_lastHost, resolvedUrl, sizeof(m_lastHost));
                if(m_f_Log) log_i("redirect %s", m_playlistContent[i]);
                return m_playlistContent[i];                            // it's a redirection, a new m3u8 playlist
            }

            // example: audio chunks
            // #EXTM3U
            // #EXT-X-TARGETDURATION:10
            // #EXT-X-MEDIA-SEQUENCE:163374040
            // #EXT-X-DISCONTINUITY
            // #EXTINF:10,title="text=\"Spot Block End\" amgTrackId=\"9876543\"",artist=" ",url="length=\"00:00:00\""
            // http://n3fa-e2.revma.ihrhls.com/zc7729/63_sdtszizjcjbz02/main/163374038.aac
            // #EXTINF:10,title="text=\"Spot Block End\" amgTrackId=\"9876543\"",artist=" ",url="length=\"00:00:00\""
            // http://n3fa-e2.revma.ihrhls.com/zc7729/63_sdtszizjcjbz02/main/163374039.aac
            if(startsWith(m_playlistContent[i], "#EXT-X-MEDIA-SEQUENCE:")){
                // do nothing, because MEDIA-SECUENCE is not set sometimes
            }
            static uint16_t targetDuration = 0;
            if(startsWith(m_playlistContent[i], "#EXT-X-TARGETDURATION:")) {
                targetDuration = atoi(m_playlistContent[i] + 22);
            }
            if(targetDuration) m_m3u8_targetDuration = targetDuration;
            if(m_f_Log) log_i("m_m3u8_targetDuration %d", m_m3u8_targetDuration);

            if(startsWith(m_playlistContent[i],"#EXTINF")) {
                if(STfromEXTINF(m_playlistContent[i])) showstreamtitle(chbuf);
                i++;
                if(i == lines) continue; // and exit for()

                char resolvedUrl[sizeof(m_lastHost)];
                const auto result = voxone::radio::resolveHlsUrl(
                    m_lastHost, m_playlistContent[i], resolvedUrl,
                    sizeof(resolvedUrl));
                if(result != voxone::radio::UrlResolutionResult::Ok) {
                    resolutionError(
                        result == voxone::radio::UrlResolutionResult::TooLong
                            ? "HLS segment URL is too long"
                            : "invalid HLS segment URL");
                    return NULL;
                }

                uint32_t hash = simpleHash(resolvedUrl);
                if(m_hashQueue.size() == 0){
                    voxone::radio::OwnedCString queuedUrl;
                    if(!queuedUrl.assign(resolvedUrl)) {
                        resolutionError("out of memory storing HLS segment URL");
                        return NULL;
                    }
                    m_hashQueue.insert(m_hashQueue.begin(), hash);
                    m_playlistURL.insert(m_playlistURL.begin(), queuedUrl.get());
                    queuedUrl.release();
                }
                else{
                    bool known = false;
                    for(int i = 0; i< m_hashQueue.size(); i++){
                        if(hash == m_hashQueue[i]){
                            if(m_f_Log) log_i("file already known %s", resolvedUrl);
                            known = true;
                        }
                    }
                    if(!known){
                        voxone::radio::OwnedCString queuedUrl;
                        if(!queuedUrl.assign(resolvedUrl)) {
                            resolutionError("out of memory storing HLS segment URL");
                            return NULL;
                        }
                        m_hashQueue.insert(m_hashQueue.begin(), hash);
                        m_playlistURL.insert(m_playlistURL.begin(), queuedUrl.get());
                        queuedUrl.release();
                    }
                }

                if(m_hashQueue.size() > 20)  m_hashQueue.pop_back();

                if(m_playlistURL.size() == 20){
                    ESP_LOGD("", "can't stuff anymore");
                    break;
                }
                continue;
            }
        }
        vector_clear_and_shrink(m_playlistContent); //clear after reading everything, m_playlistContent.size is now 0
    }

    if(m_playlistURL.size() > 0){
        if(m_playlistBuff) {free(m_playlistBuff); m_playlistBuff = NULL;}

        if(m_playlistURL[m_playlistURL.size() -1]) {
                m_playlistBuff = m_playlistURL[m_playlistURL.size() -1];
                m_playlistURL[m_playlistURL.size() -1] = NULL;
                m_playlistURL.pop_back();
                m_playlistURL.shrink_to_fit();
        }
        if(m_f_Log) log_i("now playing %s", m_playlistBuff);
        return m_playlistBuff;
    }
    else{
        return NULL;
    }
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::STfromEXTINF(char* str){
    // the result is copied in chbuf!!
    // extraxt StreamTitle from m3u #EXTINF line to icy-format
    // orig: #EXTINF:10,title="text="TitleName",artist="ArtistName"
    // conv: StreamTitle=TitleName - ArtistName
    // orig: #EXTINF:10,title="text=\"Spot Block End\" amgTrackId=\"9876543\"",artist=" ",url="length=\"00:00:00\""
    // conv: StreamTitle=text=\"Spot Block End\" amgTrackId=\"9876543\" -

    int t1, t2, t3, n0 = 0, n1 = 0, n2 = 0;

    t1 = indexOf(str, "title", 0);
    if(t1 > 0){
        strcpy(chbuf, "StreamTitle="); n0 = 12;
        t2 = t1 + 7; // title="
        t3 = indexOf(str, "\"", t2);
        while(str[t3 - 1] == '\\'){
            t3 = indexOf(str, "\"", t3 + 1);
        }
        if(t2 < 0 || t2 > t3) return false;
        n1 = t3 - t2;
        strncpy(chbuf + n0, str + t2, n1);
        chbuf[n1] = '\0';
    }

    t1 = indexOf(str, "artist", 0);
    if(t1 > 0){
        strcpy(chbuf + n0 + n1, " - ");   n1 += 3;
        t2 = indexOf(str, "=\"", t1); t2 += 2;
        t3 = indexOf(str, "\"", t2);
        if(t2 < 0 || t2 > t3) return false;
        n2 = t3 - t2;
        strncpy(chbuf + n0 + n1, str + t2, n2);
        chbuf[n0 + n1 + n2] = '\0';
        chbuf[n2] = '\0';
    }
    return true;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::processWebStream() {

    const uint16_t  maxFrameSize = InBuff.getMaxBlockSize();    // every mp3/aac frame is not bigger
    static bool     f_tmr_1s;
    static bool     f_stream;                                   // first audio data received
    static uint8_t  cnt_slow;
    static uint32_t tmr_1s;                                     // timer 1 sec
    static uint32_t lastDataMs;                                 // last bytes received from the stream

    // first call, set some values to default  - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_f_firstCall) { // runs only ont time per connection, prepare for start
        m_f_firstCall = false;
        f_stream = false;
        cnt_slow = 0;
        tmr_1s = millis();
        lastDataMs = tmr_1s;
        m_metacount = m_metaint;
        readMetadata(0, true); // reset all static vars
    }

    if(getDatamode() != AUDIO_DATA) return;              // guard
    uint32_t availableBytes = _client->available();      // available from stream
    // chunked data tramsfer - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_f_chunked && availableBytes){
        uint8_t readedBytes = 0;
        if(!m_chunkcount) chunkedDataTransfer(&readedBytes);
        if(getDatamode() != AUDIO_DATA) {stopSong(); return;}
        availableBytes = min((uint32_t)_client->available(), m_chunkcount);
    }
    // we have metadata  - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_f_metadata && availableBytes){
        if(m_metacount == 0) {
            const uint16_t metadataBytes = readMetadata(availableBytes);
            if(m_f_chunked) {
                if(metadataBytes > m_chunkcount) {log_e("chunked metadata overflow"); stopSong(); return;}
                m_chunkcount -= metadataBytes;
            }
            return;
        }
        availableBytes = min(availableBytes, m_metacount);
    }
    // timer, triggers every second  - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if((tmr_1s + 1000) < millis()) {
        f_tmr_1s = true;                                        // flag will be set every second for one loop only
        tmr_1s = millis();
    }
    // if the buffer is often almost empty issue a warning - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(InBuff.bufferFilled() > maxFrameSize) {f_tmr_1s = false; cnt_slow = 0;}
    if(f_tmr_1s){
        cnt_slow ++;
        if(cnt_slow > 50){cnt_slow = 0; f_tmr_1s = false; AUDIO_INFO("slow stream, dropouts are possible");}
    }
    // Let Player schedule retries. Keep short gaps buffered and storm-free.
    if(!availableBytes && voxone::radio::streamIsDead(
            _client->connected(), InBuff.bufferFilled() > maxFrameSize,
            millis(), lastDataMs)) {
        AUDIO_INFO("Stream lost");
        _client->stop();
        setDatamode(AUDIO_NONE);
        stopSong();
        return;
    }
    // buffer fill routine - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(availableBytes) {
        InBuff.lock();
        availableBytes = min(availableBytes, (uint32_t)InBuff.writeSpace());
        int16_t bytesAddedToBuffer = readClient(InBuff.getWritePtr(), availableBytes);

        if(bytesAddedToBuffer > 0) {
            lastDataMs = millis();
            if(m_f_metadata)            m_metacount  -= bytesAddedToBuffer;
            if(m_f_chunked)             m_chunkcount -= bytesAddedToBuffer;
            InBuff.bytesWritten(bytesAddedToBuffer);
        }
        InBuff.unlock();

        if(InBuff.bufferFilled() > maxFrameSize && !f_stream) {  // waiting for buffer filled
            f_stream = true;  // ready to play the audio data
            AUDIO_INFO("stream ready");
        }
        if(!f_stream) return;
    }

    // play audio data - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(f_stream){
        static uint8_t cnt = 0;
        cnt++;
        if(cnt == 3){requestAudioDecode(); cnt = 0;}
    }
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::processWebFile() {

    const uint32_t  maxFrameSize = InBuff.getMaxBlockSize();    // every mp3/aac frame is not bigger
    static bool     f_stream;                                   // first audio data received
    static uint32_t byteCounter;                                // count received data
    static size_t   audioDataCount;                             // counts the decoded audiodata only

    // first call, set some values to default - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_f_firstCall) { // runs only ont time per connection, prepare for start
        m_f_firstCall = false;
        m_webFileDataComplete = false;
        f_stream = false;
        byteCounter = 0;
        audioDataCount = 0;
    }

    if(!m_contentlength) {log_e("webfile without contentlength!"); stopSong(); return;} // guard

    uint32_t availableBytes = 0;
    bool localFileAtEnd = false;
    uint64_t localFilePosition = 0;
    if(m_localFileActive) {
        SdFileIoGuard fileIo(m_localFileUsesSd);
        if(fileIo) {
            availableBytes = static_cast<uint32_t>(m_localFile.available());
            localFilePosition = m_localFile.position();
            localFileAtEnd = voxone::audio::localFileAtEnd(
                m_contentlength, m_localFile.size(), localFilePosition,
                availableBytes);
        }
    } else {
        availableBytes = static_cast<uint32_t>(_client->available());
    }

    // chunked data tramsfer - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_f_chunked){
        uint8_t readedBytes = 0;
        if(!m_chunkcount) chunkedDataTransfer(&readedBytes);
        if(getDatamode() != AUDIO_DATA) return;
        availableBytes = min((uint32_t)_client->available(), m_chunkcount);
    }

    // if the buffer is often almost empty issue a warning  - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(!m_webFileDataComplete && f_stream){
        slowStreamDetection(InBuff.bufferFilled(), maxFrameSize);
    }

    const uint32_t permittedBytes = voxone::audio::webFileReadLimit(
        m_contentlength, byteCounter, m_audioDataStart, m_audioDataSize);
    int16_t bytesAddedToBuffer = 0;
    if(m_localFileActive) {
        // Do not hold the ring mutex while FAT waits for the shared SPI bus.
        // AudioTask must remain able to consume/decode already buffered data
        // while the TFT finishes its current transaction and SD reads a burst.
        InBuff.lock();
        const uint32_t totalFreeSpace = static_cast<uint32_t>(InBuff.freeSpace());
        const uint32_t contiguousWriteSpace = static_cast<uint32_t>(InBuff.writeSpace());
        availableBytes = voxone::audio::localFileReadRequest(
            availableBytes, contiguousWriteSpace, totalFreeSpace, permittedBytes);
        const bool ringTailRead = availableBytes > 0 &&
            contiguousWriteSpace < voxone::audio::kLocalFileMinimumReadBytes &&
            totalFreeSpace > contiguousWriteSpace;
        uint8_t* writePointer = InBuff.getWritePtr();
        InBuff.unlock();
        bytesAddedToBuffer = readClient(writePointer, availableBytes);
        if(ringTailRead)
            Serial.printf("##[SD-WRAP]# fatPos=%llu request=%lu read=%d free=%lu tail=%lu\n",
                          static_cast<unsigned long long>(localFilePosition),
                          static_cast<unsigned long>(availableBytes),
                          static_cast<int>(bytesAddedToBuffer),
                          static_cast<unsigned long>(totalFreeSpace),
                          static_cast<unsigned long>(contiguousWriteSpace));
        InBuff.lock();
    } else {
        InBuff.lock();
        availableBytes = min((uint32_t)InBuff.writeSpace(), availableBytes);
        availableBytes = min(permittedBytes, availableBytes);
        bytesAddedToBuffer = readClient(InBuff.getWritePtr(), availableBytes);
    }

    if(bytesAddedToBuffer > 0) {
        byteCounter  += bytesAddedToBuffer;  // Pull request #42
        if(m_f_chunked)             m_chunkcount   -= bytesAddedToBuffer;
        if(m_controlCounter == 100) audioDataCount += bytesAddedToBuffer;
        InBuff.bytesWritten(bytesAddedToBuffer);
    }
    InBuff.unlock();

    const bool countedBodyComplete = voxone::audio::webFileDataComplete(
        m_contentlength, byteCounter, m_audioDataStart, m_audioDataSize);
    if(localFileAtEnd && !countedBodyComplete && !m_webFileDataComplete)
        Serial.printf("##[SD]# verified file EOF size=%lu counted=%lu buffered=%u\n",
                      static_cast<unsigned long>(m_contentlength),
                      static_cast<unsigned long>(byteCounter),
                      static_cast<unsigned>(InBuff.bufferFilled()));
    if(countedBodyComplete || localFileAtEnd) {
        m_webFileDataComplete = true;
    }

    if((InBuff.bufferFilled() > maxFrameSize || m_webFileDataComplete) &&
       !f_stream) {  // waiting for a frame or the complete short body
        f_stream = true;  // ready to play the audio data
        uint16_t filltime = millis() - m_t0;
        AUDIO_INFO("stream ready\nbuffer filled in %d ms", filltime);
    }

    if(!f_stream) return;

    // we have a webfile, read the file header first - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_controlCounter != 100){
        const uint32_t headerBytes = m_codec == CODEC_WAV
            ? static_cast<uint32_t>(InBuff.bufferFilled())
            : m_codec == CODEC_MP3
                ? static_cast<uint32_t>(std::min(InBuff.bufferFilled(),
                                                 static_cast<size_t>(maxFrameSize)))
                : availableBytes;
        InBuff.bytesWasRead(readAudioHeader(headerBytes));
        return;
    }

    // end of webfile reached? - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_webFileDataComplete && InBuff.bufferFilled() < InBuff.getMaxBlockSize()){
        if(InBuff.bufferFilled()){
            if(!readID3V1Tag()){
                requestAudioDecode();
                return;
            }
        }
        if(m_audioTaskMutex)
            xSemaphoreTakeRecursive(m_audioTaskMutex, portMAX_DELAY);
        const bool resumeIncomplete =
            m_pcmResumeRemaining.load(std::memory_order_acquire) != 0;
        if(m_audioTaskMutex) xSemaphoreGiveRecursive(m_audioTaskMutex);
        if(resumeIncomplete) {
            AUDIO_ERROR("Resume position is beyond available audio");
            m_pcmResumeFailure.store(2, std::memory_order_release);
            stopSong();
            return;
        }
        playI2Sremains();
        stopSong(); // Correct close when play known length sound #74 and before callback #11
        AUDIO_INFO("End of webstream: \"%s\"", m_lastHost);
        if(audio_eof_stream) audio_eof_stream(m_lastHost);
        return;
    }

    // play audio data - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(f_stream){
        static uint8_t cnt = 0;
        uint8_t compression;
        if(m_codec == CODEC_WAV) compression = 1;
        else if(m_codec == CODEC_FLAC) compression = 2;
        else compression = 6;
        cnt++;
        if(cnt == compression){requestAudioDecode(); cnt = 0;}
    }
    return;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::processWebStreamTS(bool monitorTransport) {

    const uint16_t  maxFrameSize = InBuff.getMaxBlockSize();    // every mp3/aac frame is not bigger
    uint32_t        availableBytes;                             // available bytes in stream
    static bool     f_tmr_1s;
    static bool     f_stream;                                   // first audio data received
    static bool     f_firstPacket;
    static int      bytesDecoded;
    static uint32_t tmr_1s;                                     // timer 1 sec
    static uint8_t  ts_packet[188];                             // m3u8 transport stream is 188 bytes long
    size_t          ts_packetStart = 0;
    size_t          ts_packetLength = 0;
    static uint8_t  ts_packetPtr = 0;
    const uint8_t   ts_packetsize = 188;
    (void)bytesDecoded;
    // first call, set some values to default - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_f_firstCall) { // runs only ont time per connection, prepare for start
        m_tsParser.beginSegment();
        f_stream = false;
        f_firstPacket = true;
        bytesDecoded = 0;
        tmr_1s = millis();
        m_t0 = millis();
        m_segmentTransportWatchdog.begin(
            m_f_contentLength, m_contentlength, m_f_chunked, m_t0);
        ts_packetPtr = 0;
        m_controlCounter = 0;
        m_f_firstCall = false;
    }

    if(getDatamode() != AUDIO_DATA) return;        // guard

    if(InBuff.freeSpace() < maxFrameSize && f_stream){requestAudioDecode(); return;}

    availableBytes = _client->available();
    if(availableBytes){
        uint8_t readedBytes = 0;
        if(m_f_chunked) {
            if(!m_chunkcount) chunkedDataTransfer(&readedBytes);
            if(m_chunkState == CHUNK_DONE) {
                m_segmentTransportWatchdog.chunkComplete();
                availableBytes = 0;
            }
            else {
                if(getDatamode() != AUDIO_DATA) return;
                availableBytes = min((uint32_t)_client->available(), m_chunkcount);
            }
        }
        availableBytes = m_segmentTransportWatchdog.readLimit(availableBytes);
        const uint32_t requested = min(availableBytes, (uint32_t)(ts_packetsize - ts_packetPtr));
        int res = readClient(ts_packet + ts_packetPtr, requested);
        if(res > 0){
            m_segmentTransportWatchdog.received(static_cast<uint32_t>(res), millis());
            if(m_f_chunked) m_chunkcount -= res;
            ts_packetPtr += res;
            if(ts_packetPtr < ts_packetsize)  return;
            ts_packetPtr = 0;
            if(f_firstPacket){  // search for ID3 Header in the first packet
                f_firstPacket = false;
                const size_t ID3_HeaderSize = process_m3u8_ID3_Header(ts_packet);
                if(ID3_HeaderSize > ts_packetsize){
                    log_e("ID3 Header is too big");
                    stopSong();
                    return;
                }
                if(ID3_HeaderSize){
                    memcpy(ts_packet, &ts_packet[ID3_HeaderSize], ts_packetsize - ID3_HeaderSize);
                    ts_packetPtr = ts_packetsize - ID3_HeaderSize;
                    return;
                }
            }
            const auto parsed = m_tsParser.parse(ts_packet, sizeof(ts_packet));
            const auto recovery = m_tsRecoveryPolicy.observe(parsed);
            if(recovery == voxone::audio::TsRecoveryAction::AbortStream) {
                if(parsed.status == voxone::audio::TsParseStatus::UnsupportedAudio) {
                    AUDIO_ERROR("MPEG-TS stream uses unsupported AAC LATM");
                }
                else {
                    AUDIO_ERROR("MPEG-TS recovery aborted: %s (malformed=%u, no-audio=%u, last=%s)",
                                voxone::audio::tsRecoveryAbortReasonText(m_tsRecoveryPolicy.abortReason()),
                                static_cast<unsigned>(m_tsRecoveryPolicy.malformedWithoutAudio()),
                                static_cast<unsigned>(m_tsRecoveryPolicy.packetsWithoutAudio()),
                                voxone::audio::tsParseErrorText(parsed.error));
                }
                _client->stop();
                setDatamode(AUDIO_NONE);
                stopSong();
                return;
            }
            if(recovery == voxone::audio::TsRecoveryAction::DropPacket &&
               m_f_Log) {
                log_w("MPEG-TS discarded malformed packet %u/%u: %s",
                      static_cast<unsigned>(m_tsRecoveryPolicy.malformedWithoutAudio()),
                      static_cast<unsigned>(voxone::audio::TsStreamRecoveryPolicy::kMaxMalformedWithoutAudio),
                      voxone::audio::tsParseErrorText(parsed.error));
            }
            if(parsed.status == voxone::audio::TsParseStatus::Discontinuity) {
                if(m_f_Log)
                    log_w("MPEG-TS discontinuity: %s",
                          voxone::audio::tsParseErrorText(parsed.error));
            }
            if(parsed.status == voxone::audio::TsParseStatus::AudioData) {
                ts_packetStart = parsed.audioOffset;
                ts_packetLength = parsed.audioLength;
            }
            else {
                ts_packetStart = 0;
                ts_packetLength = 0;
            }

            if(ts_packetLength) {
                InBuff.lock();
                size_t ws = InBuff.writeSpace();
                if(ws >= ts_packetLength){
                    memcpy(InBuff.getWritePtr(), ts_packet + ts_packetStart, ts_packetLength);
                    InBuff.bytesWritten(ts_packetLength);
                }
                else{
                    memcpy(InBuff.getWritePtr(), ts_packet + ts_packetStart, ws);
                    InBuff.bytesWritten(ws);
                    memcpy(InBuff.getWritePtr(), &ts_packet[ws + ts_packetStart], ts_packetLength -ws);
                    InBuff.bytesWritten(ts_packetLength -ws);
                }
                InBuff.unlock();
            }
        }

    }

    // timer, triggers every second - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(static_cast<uint32_t>(millis() - tmr_1s) >= 1000) {
        f_tmr_1s = true;                                        // flag will be set every second for one loop only
        tmr_1s = millis();
    }

    // if the buffer is often almost empty issue a warning  - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(InBuff.bufferFilled() < maxFrameSize && f_stream){
        static uint8_t cnt_slow = 0;
        cnt_slow ++;
        if(f_tmr_1s) {
            if(cnt_slow > 50 && audio_info) audio_info("slow stream, dropouts are possible");
            f_tmr_1s = false;
            cnt_slow = 0;
        }
    }

    const auto transport = m_segmentTransportWatchdog.evaluate(
        monitorTransport, _client->connected(),
        static_cast<uint32_t>(_client->available()),
        InBuff.bufferFilled() > maxFrameSize, ts_packetPtr, millis());
    if(transport == voxone::radio::SegmentTransportResult::RecoverStation) {
        AUDIO_INFO("HLS/TS transport stalled; returning recovery to Player");
        _client->stop();
        setDatamode(AUDIO_NONE);
        stopSong();
        return;
    }
    if(transport == voxone::radio::SegmentTransportResult::SegmentComplete) {
        m_f_continue = true;
        return;
    }

    // buffer fill routine  - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(true) { // statement has no effect
        if(InBuff.bufferFilled() > maxFrameSize && !f_stream) {  // waiting for buffer filled
            f_stream = true;  // ready to play the audio data
            uint16_t filltime = millis() - m_t0;
            if(m_f_Log) AUDIO_INFO("stream ready");
            if(m_f_Log) AUDIO_INFO("buffer filled in %d ms", filltime);
        }
        if(!f_stream) return;
    }

    // play audio data - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(f_stream){
        static uint8_t cnt = 0;
        cnt++;
        if(cnt == 6){requestAudioDecode(); cnt = 0;}
    }
    return;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::processWebStreamHLS(bool monitorTransport) {

    const uint16_t  maxFrameSize = InBuff.getMaxBlockSize();    // every mp3/aac frame is not bigger
    uint32_t        availableBytes;                             // available bytes in stream
    static bool     f_tmr_1s;
    static bool     f_stream;                                   // first audio data received
    static int      bytesDecoded;
    static uint32_t tmr_1s;                                     // timer 1 sec
    (void)bytesDecoded;
    // first call, set some values to default - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_f_firstCall) { // runs only ont time per connection, prepare for start
        f_stream = false;
        bytesDecoded = 0;
        tmr_1s = millis();
        m_t0 = millis();
        m_segmentTransportWatchdog.begin(
            m_f_contentLength, m_contentlength, m_f_chunked, m_t0);
         m_f_firstCall = false;
    }

    if(getDatamode() != AUDIO_DATA) return;        // guard

    availableBytes = _client->available();
    if(availableBytes){
        uint8_t readedBytes = 0;
        if(m_f_chunked) {
            if(!m_chunkcount) chunkedDataTransfer(&readedBytes);
            if(m_chunkState == CHUNK_DONE) {
                m_segmentTransportWatchdog.chunkComplete();
                availableBytes = 0;
            }
            else {
                if(getDatamode() != AUDIO_DATA) return;
                availableBytes = min((uint32_t)_client->available(), m_chunkcount);
            }
        }
        availableBytes = m_segmentTransportWatchdog.readLimit(availableBytes);
        int bytesWasWritten = 0;
        InBuff.lock();
        if(InBuff.writeSpace() >= availableBytes){
            bytesWasWritten = readClient(InBuff.getWritePtr(), availableBytes);
        }
        else{
            bytesWasWritten = readClient(InBuff.getWritePtr(), InBuff.writeSpace());
        }
        if(bytesWasWritten > 0) {
            m_segmentTransportWatchdog.received(
                static_cast<uint32_t>(bytesWasWritten), millis());
            InBuff.bytesWritten(bytesWasWritten);
            if(m_f_chunked) m_chunkcount -= bytesWasWritten;
        }
        InBuff.unlock();
    }

    // timer, triggers every second - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(static_cast<uint32_t>(millis() - tmr_1s) >= 1000) {
        f_tmr_1s = true;                                        // flag will be set every second for one loop only
        tmr_1s = millis();
    }

    // if the buffer is often almost empty issue a warning  - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(InBuff.bufferFilled() < maxFrameSize && f_stream){
        static uint8_t cnt_slow = 0;
        cnt_slow ++;
        if(f_tmr_1s) {
            if(cnt_slow > 25 && audio_info) audio_info("slow stream, dropouts are possible");
            f_tmr_1s = false;
            cnt_slow = 0;
        }
    }

    const auto transport = m_segmentTransportWatchdog.evaluate(
        monitorTransport, _client->connected(),
        static_cast<uint32_t>(_client->available()),
        InBuff.bufferFilled() > maxFrameSize, 0, millis());
    if(transport == voxone::radio::SegmentTransportResult::RecoverStation) {
        AUDIO_INFO("HLS transport stalled; returning recovery to Player");
        _client->stop();
        setDatamode(AUDIO_NONE);
        stopSong();
        return;
    }
    if(transport == voxone::radio::SegmentTransportResult::SegmentComplete) {
        m_f_continue = true;
        return;
    }

    if(InBuff.bufferFilled() > maxFrameSize && !f_stream) {  // waiting for buffer filled
        f_stream = true;  // ready to play the audio data
        uint16_t filltime = millis() - m_t0;
        if(m_f_Log) AUDIO_INFO("stream ready");
        if(m_f_Log) AUDIO_INFO("buffer filled in %d ms", filltime);
    }

    // play audio data - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(f_stream) requestAudioDecode();
    return;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::playAudioData(){

    InBuff.lock();
    const size_t filled = InBuff.bufferFilled();
    const size_t frameBytes = InBuff.getMaxBlockSize();
    const bool finalWebFileBytes = m_webFileDataComplete && filled > 0;
    m_audioBufferMetrics.observe(filled, frameBytes, finalWebFileBytes);
    if(filled < frameBytes && !finalWebFileBytes) {
        InBuff.unlock();
        return;
    }

    const size_t bytesToDecode = min(filled, frameBytes);
    int bytesDecoded = sendBytes(InBuff.getReadPtr(), bytesToDecode);

    if(bytesDecoded < 0) {  // no syncword found or decode error, try next chunk
        log_i("err bytesDecoded %i", bytesDecoded);
        uint8_t next = 200;
        if(InBuff.bufferFilled() < next) next = InBuff.bufferFilled();
        InBuff.bytesWasRead(next); // try next chunk
        m_bytesNotDecoded += next;
    }
    else {
        if(bytesDecoded > 0) {
            InBuff.bytesWasRead(bytesDecoded);
            InBuff.unlock();
            return;
        }
        if(bytesDecoded == 0) {
            InBuff.unlock();
            return; // syncword at pos0 found
        }
    }

    InBuff.unlock();
    return;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::parseHttpResponseHeader() { // this is the response to a GET / request
    static uint32_t notavailablefor = 0;
    if(getDatamode() != HTTP_RESPONSE_HEADER) return false;
    if(_client->available() == 0) {
      if (notavailablefor == 0) notavailablefor = millis();
      // No buffered header bytes remain after FIN/RST. End this attempt so
      // Player can apply its existing reconnect/STOP policy immediately.
      if (!_client->connected() || millis() - notavailablefor > HEADER_TIMEOUT) {
        notavailablefor = 0;
        if(audio_showstation) audio_showstation("");
        if(audio_icydescription) audio_icydescription("");
        if(audio_icyurl) audio_icyurl("");
        AUDIO_ERROR("Host not available");
        m_lastHost[0] = '\0';
        setDatamode(AUDIO_NONE);
        stopSong();
      } else {
        // A running Player has no idle queue wait. On dual-core Arduino,
        // returning here without blocking starves IDLE0 until its WDT fires.
        // Keep the header deadline, but give idle one scheduler tick.
        vTaskDelay(1);
      }
      return false;
    }
    notavailablefor = 0;
    char rhl[256]; // responseHeaderline
    char redirectUrl[256] = {};
    bool ct_seen = false;
    int httpStatus = 0;
    uint32_t ctime = millis();
    uint32_t timeout = 2500; // ms
    while(true){  // outer while
        uint16_t pos = 0;
        if((millis() - ctime) > timeout) {
            log_e("timeout");
            goto exit;
        }
        while(_client->available()){
            uint8_t b = readClient();
            if(b == '\n') {
                if(!pos){ // empty line received, is the last line of this responseHeader
                    if(voxone::radio::httpResponseAction(httpStatus) ==
                       voxone::radio::HttpResponseAction::Redirect) {
                        if(!redirectUrl[0]) {
                            AUDIO_ERROR("HTTP redirect %d without Location", httpStatus);
                            goto exit;
                        }
                        while(_client->available()) readClient();
                        return followResolutionUrl(redirectUrl, "redirect");
                    }
                    if(ct_seen) goto lastToDo;
                    char absentContentType[] = "";
                    if(parseContentType(absentContentType)) goto lastToDo;
                    goto exit;
                }
                break;
            }
            if(b == '\r') rhl[pos] = 0;
            if(b < 0x20) continue;
            rhl[pos] = b;
            pos++;
            if(pos == sizeof(rhl) - 1U) {
                pos = sizeof(rhl) - 2U;
                continue;
            }
            if(pos == sizeof(rhl) - 2U) {
                rhl[pos] = '\0';
                if(m_f_Log) log_i("responseHeaderline overflow");
            }
        } // inner while

        if(!pos){vTaskDelay(3); continue;}

        if(m_f_Log) {log_i("httpResponseHeader: %s", rhl);}

        int16_t posColon = indexOf(rhl, ":", 0); // lowercase all letters up to the colon
        if(posColon >= 0) {
            for(int i=0; i< posColon; i++) {
                rhl[i] = toLowerCase(rhl[i]);
            }
        }

        if(startsWith(rhl, "HTTP/")){ // HTTP status and redirect decision
            if(sscanf(rhl, "%*s %d", &httpStatus) != 1) {
                AUDIO_ERROR("Malformed HTTP status: %s", rhl);
                goto exit;
            }
            if(voxone::radio::httpResponseAction(httpStatus) ==
               voxone::radio::HttpResponseAction::Error) {
                AUDIO_ERROR("HTTP status %d not supported", httpStatus);
                if(audio_showstreamtitle) audio_showstreamtitle(rhl);
                goto exit;
            }
        }

        else if(startsWith(rhl, "content-type:")){ // content-type: text/html; charset=UTF-8
            if(voxone::radio::httpResponseAction(httpStatus) !=
               voxone::radio::HttpResponseAction::Redirect) {
                int idx = indexOf(rhl + 13, ";");
                if(idx >0) rhl[13 + idx] = '\0';
                if(parseContentType(rhl + 13)) ct_seen = true;
                else goto exit;
            }
        }

        else if(startsWith(rhl, "location:")) {
            const char* location = rhl + 9;
            const auto result = voxone::radio::resolveRelativeUrl(
                m_lastHost, location, redirectUrl, sizeof(redirectUrl));
            if(result != voxone::radio::UrlResolutionResult::Ok) {
                AUDIO_ERROR("Invalid redirect Location: %s", location);
                goto exit;
            }
        }

        else if(startsWith(rhl, "content-encoding:")){
            if(indexOf(rhl, "gzip")){
                AUDIO_INFO("can't extract gzip");
                goto exit;
            }
        }

        else if(startsWith(rhl, "content-disposition:")) {
            int pos1, pos2; // pos3;
            // e.g we have this headerline:  content-disposition: attachment; filename=stream.asx
            // filename is: "stream.asx"
            pos1 = indexOf(rhl, "filename=", 0);
            if(pos1 > 0){
                pos1 += 9;
                if(rhl[pos1] == '\"') pos1++;  // remove '\"' around filename if present
                pos2 = strlen(rhl);
                if(rhl[pos2 - 1] == '\"') rhl[pos2 - 1] = '\0';
            }
            AUDIO_INFO("Filename is %s", rhl + pos1);
        }

        // if(startsWith(rhl, "set-cookie:")         ||
        //         startsWith(rhl, "pragma:")        ||
        //         startsWith(rhl, "expires:")       ||
        //         startsWith(rhl, "cache-control:") ||
        //         startsWith(rhl, "icy-pub:")       ||
        //         startsWith(rhl, "p3p:")           ||
        //         startsWith(rhl, "accept-ranges:") ){
        //     ; // do nothing
        // }

        else if(startsWith(rhl, "connection:")) {
            for(char* value = rhl + 11; *value; ++value)
                *value = toLowerCase(*value);
            if(indexOf(rhl, "close", 0) >= 0) m_f_connectionClose = true;
        }

        else if(startsWith(rhl, "icy-genre:")) {
            ; // do nothing Ambient, Rock, etc
        }

        else if(startsWith(rhl, "icy-br:")) {
            const char* c_bitRate = (rhl + 7);
            int32_t br = atoi(c_bitRate); // Found bitrate tag, read the bitrate in Kbit
            br = br * 1000;
            setBitrate(br);
            sprintf(chbuf, "%lu", getBitRate());
            if(audio_bitrate) audio_bitrate(chbuf);
        }

        else if(startsWith(rhl, "icy-metaint:")) {
            const char* c_metaint = (rhl + 12);
            int32_t i_metaint = atoi(c_metaint);
            m_metaint = i_metaint;
            if(m_metaint) m_f_metadata = true;                            // Multimediastream
        }

        else if(startsWith(rhl, "icy-name:")) {
            char* c_icyname = (rhl + 9); // Get station name
            trim(c_icyname);
            if(strlen(c_icyname) > 0) {
                if(!m_f_Log) AUDIO_INFO("icy-name: %s", c_icyname);
                if(audio_showstation) audio_showstation(c_icyname);
            }
        }

        else if(startsWith(rhl, "content-length:")) {
            const char* c_cl = (rhl + 15);
            char* end = nullptr;
            const unsigned long long parsed = strtoull(c_cl, &end, 10);
            while(end && *end == ' ') ++end;
            if(!end || end == c_cl || *end || parsed > UINT32_MAX) {
                AUDIO_ERROR("Invalid content-length: %s", c_cl);
                goto exit;
            }
            m_contentlength = static_cast<uint32_t>(parsed);
            m_f_contentLength = true;
            m_streamType = ST_WEBFILE; // Stream comes from a fileserver
            if(m_f_Log) AUDIO_INFO("content-length: %lu", m_contentlength);
        }

        else if(startsWith(rhl, "icy-description:")) {
            const char* c_idesc = (rhl + 16);
            while(c_idesc[0] == ' ') c_idesc++;
            latinToUTF8(rhl, sizeof(rhl)); // if already UTF-0 do nothing, otherwise convert to UTF-8
            if(audio_icydescription) audio_icydescription(c_idesc);
        }

        else if((startsWith(rhl, "transfer-encoding:"))){
            if(endsWith(rhl, "chunked") || endsWith(rhl, "Chunked") ) { // Station provides chunked transfer
                m_f_chunked = true;
                if(!m_f_Log) AUDIO_INFO("chunked data transfer");
                m_chunkcount = 0;                         // Expect chunkcount in DATA
                m_chunkLineLength = 0;
                m_chunkState = CHUNK_SIZE;
                m_chunkHasDigits = false;
            }
        }

        else if(startsWith(rhl, "icy-url:")) {
            char* icyurl = (rhl + 8);
            trim(icyurl);
            if(audio_icyurl) audio_icyurl(icyurl);
        }

        else if(startsWith(rhl, "www-authenticate:")) {
            AUDIO_INFO("authentification failed, wrong credentials?");
            goto exit;
        }
        else {;}
    } // outer while

    exit:  // termination condition
        if(audio_showstation) audio_showstation("");
        if(audio_icydescription) audio_icydescription("");
        if(audio_icyurl) audio_icyurl("");
        m_lastHost[0] = '\0';
        setDatamode(AUDIO_NONE);
        stopSong();
        return false;

    lastToDo:
        if(m_codec != CODEC_NONE){
            setDatamode(AUDIO_DATA); // Expecting data now
            if(!initializeDecoder()) return false;
            if(m_f_Log) {log_i("Switch to DATA, metaint is %d", m_metaint);}
            if(m_playlistFormat != FORMAT_M3U8 && audio_lasthost) audio_lasthost(m_lastHost);
            m_controlCounter = 0;
            m_f_firstCall = true;
        }
        else if(m_playlistFormat != FORMAT_NONE){
            setDatamode(AUDIO_PLAYLISTINIT); // playlist expected
            if(m_f_Log) {log_i("now parse playlist");}
        }
        else{
            AUDIO_INFO("unknown content found at: %s", m_lastHost);
            AUDIO_ERROR("unknown content found at: %s", m_lastHost);
            goto exit;
        }
        return true;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio:: initializeDecoder(){
    switch(m_codec){
        case CODEC_MP3:
            if(!MP3Decoder_AllocateBuffers()) goto exit;
            AUDIO_INFO("MP3Decoder has been initialized, free Heap: %lu bytes", ESP.getFreeHeap());
            InBuff.changeMaxBlockSize(m_frameSizeMP3);
            break;
        case CODEC_AAC:
            if(!AACDecoder_IsInit()){
                if(!AACDecoder_AllocateBuffers()) goto exit;
                AUDIO_INFO("AACDecoder has been initialized, free Heap: %lu bytes", ESP.getFreeHeap());
                InBuff.changeMaxBlockSize(m_frameSizeAAC);
            }
            break;
        case CODEC_M4A:
            if(!AACDecoder_IsInit()){
                if(!AACDecoder_AllocateBuffers()) goto exit;
                AUDIO_INFO("AACDecoder has been initialized, free Heap: %lu bytes", ESP.getFreeHeap());
                InBuff.changeMaxBlockSize(m_frameSizeAAC);
            }
            break;
        case CODEC_FLAC:
            if(!audioPsramFound() || !InBuff.havePSRAM()){
                AUDIO_INFO("FLAC requires the PSRAM input buffer; DRAM fallback is too small");
                goto exit;
            }
            if(!FLACDecoder_AllocateBuffers()) goto exit;
            InBuff.changeMaxBlockSize(m_frameSizeFLAC);
            AUDIO_INFO("FLACDecoder has been initialized, free Heap: %lu bytes", ESP.getFreeHeap());
            break;
        case CODEC_WAV:
            InBuff.changeMaxBlockSize(m_frameSizeWav);
            break;
        case CODEC_OGG:
            m_codec = CODEC_OGG;
            AUDIO_INFO("ogg not supported");
            AUDIO_ERROR("ogg not supported");
            goto exit;
            break;
        default:
            goto exit;
            break;
    }
    return true;

    exit:
        AUDIO_ERROR("Not enough free memory to initialize the decoder: %lu bytes free", ESP.getFreeHeap());
        stopSong();
        return false;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::parseContentType(char* ct) {

    enum : int {CT_NONE, CT_WAV, CT_OGG, CT_PLS, CT_M3U, CT_ASX,
                CT_M3U8, CT_TXT};

    voxone::radio::AudioFormat hint = voxone::radio::AudioFormat::Unknown;
    if(m_expectedCodec == CODEC_MP3) hint = voxone::radio::AudioFormat::Mp3;
    if(m_expectedCodec == CODEC_AAC) hint = voxone::radio::AudioFormat::Aac;
    if(m_expectedCodec == CODEC_M4A) hint = voxone::radio::AudioFormat::M4aAac;
    if(m_expectedCodec == CODEC_FLAC) hint = voxone::radio::AudioFormat::Flac;
    const auto detected = voxone::radio::detectAudioFormat(ct, hint);

    m_codec = CODEC_NONE;
    switch(detected.format) {
        case voxone::radio::AudioFormat::Mp3: m_codec = CODEC_MP3; break;
        case voxone::radio::AudioFormat::Aac:
            m_codec = CODEC_AAC;
            if(detected.aacPlus && m_playlistFormat == FORMAT_M3U8) m_f_ts = true;
            if(detected.transportStream) m_f_ts = true;
            break;
        case voxone::radio::AudioFormat::M4aAac: m_codec = CODEC_M4A; break;
        case voxone::radio::AudioFormat::Flac: m_codec = CODEC_FLAC; break;
        case voxone::radio::AudioFormat::Unknown: break;
    }
    if(m_codec != CODEC_NONE) {
        const char* format = m_codec == CODEC_MP3 ? "mp3" :
                             m_codec == CODEC_FLAC ? "flac" : "aac";
        if(m_f_Log) log_i("ContentType %s, format is %s%s", ct, format,
                         detected.source == voxone::radio::AudioFormatSource::Hint
                             ? " (URL hint)" : "");
        if(audio_info) {
            snprintf(chbuf, sizeof(chbuf), "format is %s", format);
            audio_info(chbuf);
        }
        return true;
    }

    strlwr(ct);
    trim(ct);

    int ct_val = CT_NONE;

    if(!ct[0] && m_expectedPlsFmt != FORMAT_NONE) ct_val = CT_TXT;
    else if(!strcmp(ct, "audio/wav"))        ct_val = CT_WAV;
    else if(!strcmp(ct, "audio/x-wav"))      ct_val = CT_WAV;

    else if(!strcmp(ct, "audio/scpls"))      ct_val = CT_PLS;
    else if(!strcmp(ct, "audio/x-scpls"))    ct_val = CT_PLS;
    else if(!strcmp(ct, "application/pls+xml")) ct_val = CT_PLS;
    else if(!strcmp(ct, "audio/mpegurl"))    ct_val = CT_M3U;
    else if(!strcmp(ct, "audio/x-mpegurl"))  ct_val = CT_M3U;
    else if(!strcmp(ct, "audio/ms-asf"))     ct_val = CT_ASX;
    else if(!strcmp(ct, "video/x-ms-asf"))   ct_val = CT_ASX;

    else if(!strcmp(ct, "application/ogg"))  ct_val = CT_OGG;
    else if(!strcmp(ct, "application/vnd.apple.mpegurl")) ct_val = CT_M3U8;
    else if(!strcmp(ct, "application/x-mpegurl")) ct_val =CT_M3U8;

    else if(!strcmp(ct, "application/octet-stream")) ct_val = CT_TXT; // ??? listen.radionomy.com/1oldies before redirection
    else if(!strcmp(ct, "text/plain"))       ct_val = CT_TXT;

    else if(ct_val == CT_NONE){
        AUDIO_INFO("ContentType %s not supported", ct);
        AUDIO_ERROR("ContentType %s not supported", ct);
        return false; // nothing valid had been seen
    }
    else {;}

    switch(ct_val){
        case CT_WAV:
            m_codec = CODEC_WAV;
            if(m_f_Log) { log_i("ContentType %s, format is wav", ct); }
            if(audio_info) audio_info("format is wav");
            break;
        case CT_OGG:
            m_codec = CODEC_OGG;
            if(m_f_Log) { log_i("ContentType %s found", ct); }
            if(audio_info) audio_info("format is ogg");
            break;

        case CT_PLS:
            m_playlistFormat = FORMAT_PLS;
            break;
        case CT_M3U:
            m_playlistFormat = FORMAT_M3U;
            break;
        case CT_ASX:
            m_playlistFormat = FORMAT_ASX;
            break;
        case CT_M3U8:
            m_playlistFormat = FORMAT_M3U8;
            break;
        case CT_TXT: // overwrite text/plain
            if(m_expectedPlsFmt == FORMAT_ASX){ m_playlistFormat = FORMAT_ASX;  if(m_f_Log) log_i("set playlist format to ASX");}
            if(m_expectedPlsFmt == FORMAT_M3U){ m_playlistFormat = FORMAT_M3U;  if(m_f_Log) log_i("set playlist format to M3U");}
            if(m_expectedPlsFmt == FORMAT_M3U8){m_playlistFormat = FORMAT_M3U8; if(m_f_Log) log_i("set playlist format to M3U8");}
            if(m_expectedPlsFmt == FORMAT_PLS){ m_playlistFormat = FORMAT_PLS;  if(m_f_Log) log_i("set playlist format to PLS");}
            break;
        default:
            AUDIO_INFO("%s, unsupported audio format", ct);
            return false;
            break;
    }
    return true;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::showstreamtitle(const char* ml) {
    // example for ml:
    // StreamTitle='Oliver Frank - Mega Hitmix';StreamUrl='www.radio-welle-woerthersee.at';
    // or adw_ad='true';durationMilliseconds='10135';adId='34254';insertionType='preroll';

    if(!ml) return;
    int16_t idx1, idx2;
    char field[sizeof(chbuf)]{};
    auto copyField = [&](int16_t start, int16_t end) -> size_t {
        if(start < 0) {field[0] = '\0'; return 0;}
        const size_t available = strlen(ml + start);
        const size_t requested = end > start
            ? min(static_cast<size_t>(end - start), available)
            : available;
        const size_t length = min(requested, sizeof(field) - 1);
        memcpy(field, ml + start, length);
        field[length] = '\0';
        return length;
    };
    auto fieldHash = [](const char* value) -> uint16_t {
        uint16_t hash = 0;
        for(size_t i = 0; value[i]; ++i) hash += value[i] * (i + 1);
        return hash;
    };

    idx1 = indexOf(ml, "StreamTitle=", 0);
    if(idx1 >= 0){                                                              // Streamtitle found
        idx2 = indexOf(ml, ";", idx1);
        size_t length = copyField(idx1, idx2);
        const uint16_t hash = fieldHash(field);

        if(m_streamTitleHash != hash){
            m_streamTitleHash = hash;
            if(audio_info) audio_info(field);
            uint8_t pos = 12;                                                   // remove "StreamTitle="
            if(pos < length && field[pos] == '\'') pos++;                       // remove leading  \'
            if(length && field[length - 1] == '\'') field[--length] = '\0';     // remove trailing \'
            if(pos + 2 < length && static_cast<uint8_t>(field[pos]) == 0xEF &&
               static_cast<uint8_t>(field[pos+1]) == 0xBB &&
               static_cast<uint8_t>(field[pos+2]) == 0xBF) pos+=3;               // remove ZERO WIDTH NO-BREAK SPACE
            if(audio_showstreamtitle) audio_showstreamtitle(field + (pos < length ? pos : length));
        }
    }
    m_streamTitleHash = 0;
    idx1 = indexOf(ml, "StreamUrl=", 0);
    idx2 = indexOf(ml, ";", idx1);
    if(idx1 >= 0 && idx2 > idx1){                                               // StreamURL found
        copyField(idx1, idx2);
        const uint16_t hash = fieldHash(field);
        if(m_streamTitleHash != hash){
            m_streamTitleHash = hash;
            if(audio_info) audio_info(field);
        }
    }

    idx1 = indexOf(ml, "adw_ad=", 0);
    if(idx1 >= 0){                                                              // Advertisement found
        idx1 = indexOf(ml, "durationMilliseconds=", 0);
        idx2 = indexOf(ml, ";", idx1);
        if(idx1 >= 0 && idx2 > idx1){
            size_t length = copyField(idx1, idx2);
            if(audio_info) audio_info(field);
            uint8_t pos = 21;                                                   // remove "StreamTitle="
            if(pos < length && field[pos] == '\'') pos++;                       // remove leading  \'
            if(length && field[length - 1] == '\'') field[--length] = '\0';     // remove trailing \'
            if(audio_commercial) audio_commercial(field + (pos < length ? pos : length));
        }
    }
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::showCodecParams(){
    // print Codec Parameter (mp3, aac) in audio_info()

    AUDIO_INFO("Channels: %i", getChannels());
    AUDIO_INFO("SampleRate: %lu", getSampleRate());
    AUDIO_INFO("BitsPerSample: %i", getBitsPerSample());
    if(getBitRate()) {AUDIO_INFO("BitRate: %lu", getBitRate());}
    else             {AUDIO_INFO("BitRate: N/A");}

    if(m_codec == CODEC_AAC || m_codec == CODEC_M4A){
        uint8_t answ;
        if((answ = AACGetFormat()) < 4){
            const char hf[4][8] = {"unknown", "ADTS", "ADIF", "RAW"};
            sprintf(chbuf, "AAC HeaderFormat: %s", hf[answ]);
            audio_info(chbuf);
        }
        if(answ == 1){ // ADTS Header
            const char co[2][23] = {"MPEG-4", "MPEG-2"};
            sprintf(chbuf, "AAC Codec: %s", co[AACGetID()]);
            audio_info(chbuf);
            if(AACGetProfile() <5){
                const char pr[4][23] = {"Main", "LowComplexity", "Scalable Sampling Rate", "reserved"};
                sprintf(chbuf, "AAC Profile: %s", pr[answ]);
                audio_info(chbuf);
            }
        }
    }
}
//---------------------------------------------------------------------------------------------------------------------
int Audio::findNextSync(uint8_t* data, size_t len){
    // Mp3 and aac audio data are divided into frames. At the beginning of each frame there is a sync word.
    // The sync word is 0xFFF. This is followed by information about the structure of the frame.
    // Wav files have no frames
    // Return: 0 the synchronous word was found at position 0
    //         > 0 is the offset to the next sync word
    //         -1 the sync word was not found within the block with the length len

    int nextSync;
    static uint32_t swnf = 0;
    if(m_codec == CODEC_WAV)  {
        m_f_playing = true; nextSync = 0;
    }
    if(m_codec == CODEC_MP3) {
        nextSync = MP3FindSyncWord(data, len);
    }
    if(m_codec == CODEC_AAC) {
        nextSync = AACFindSyncWord(data, len);
    }
    if(m_codec == CODEC_M4A) {
        AACSetRawBlockParams(0, 2,44100, 1); m_f_playing = true; nextSync = 0;
    }
    if(m_codec == CODEC_FLAC) {
        FLACSetRawBlockParams(m_flacNumChannels,   m_flacSampleRate,
                              m_flacBitsPerSample, m_flacTotalSamplesInStream, m_audioDataSize);
        nextSync = FLACFindSyncWord(data, len);
    }
    if(nextSync == -1) {
         if(audio_info && swnf == 0) audio_info("syncword not found");
         swnf++; // syncword not found counter, can be multimediadata
     }
     if (nextSync == 0){
         if(audio_info && swnf>0){
             sprintf(chbuf, "syncword not found %lu times", swnf);
             audio_info(chbuf);
             swnf = 0;
         }
         else {
             if(audio_info) audio_info("syncword found at pos 0");
         }
     }
     if(nextSync > 0){
         AUDIO_INFO("syncword found at pos %i", nextSync);
     }
     return nextSync;
}
//---------------------------------------------------------------------------------------------------------------------
int Audio::sendBytes(uint8_t* data, size_t len) {
    // STOP/source change is published by another task. A decoded frame may be
    // in progress, but the skip path must not deliver it to I2S afterward.
    if(connectionStopRequested()) return 0;
    int bytesLeft;
    static bool f_setDecodeParamsOnce = true;
    int nextSync = 0;
    if(!m_f_playing) {
        f_setDecodeParamsOnce = true;
        nextSync = findNextSync(data, len);
        if(nextSync == 0) { m_f_playing = true;}
        return nextSync;
    }
    // m_f_playing is true at this pos
    m_curSample = 0;
    bytesLeft = len;
    int ret = 0;
    int bytesDecoded = 0;

    switch(m_codec){
        case CODEC_WAV:      memmove(m_outBuff, data , len); //copy len data in outbuff and set validsamples and bytesdecoded=len
                             if(getBitsPerSample() == 16) m_validSamples = len / (2 * getChannels());
                             if(getBitsPerSample() == 8 ) m_validSamples = len / 2;
                             bytesLeft = 0; break;
        case CODEC_MP3:      ret = MP3Decode(data, &bytesLeft, m_outBuff, 0); break;
        case CODEC_AAC:      ret = AACDecode(data, &bytesLeft, m_outBuff);    break;
        case CODEC_M4A:      ret = AACDecode(data, &bytesLeft, m_outBuff);    break;
        case CODEC_FLAC:     ret = FLACDecode(data, &bytesLeft, m_outBuff);   break;
        default: {log_e("no valid codec found codec = %d", m_codec); stopSong();}
    }

    bytesDecoded = len - bytesLeft;
    if(connectionStopRequested()) return bytesDecoded;
    if(bytesDecoded == 0 && ret == 0){ // unlikely framesize
            if(audio_info) audio_info("framesize is 0, start decoding again");
            m_f_playing = false; // seek for new syncword
        // we're here because there was a wrong sync word
        // so skip two sync bytes and seek for next
        return 1;
    }
    if(ret < 0) { // Error, skip the frame...
        if(m_codec == CODEC_FLAC) {
            const bool hadMeasuredBitrate = m_flacBitrateMeter.bitrateBps() != 0;
            m_flacBitrateMeter.reset();
            if(hadMeasuredBitrate && audio_bitrate) audio_bitrate("0");
        }
        if(m_f_Log) if(m_codec == CODEC_M4A){log_i("begin not found"); return 1;}
        if (radioCanUseI2S()) {
            voxone::i2s_output::Guard outputGuard(kI2SOutputLockWait);
            if(outputGuard && radioCanUseI2S())
                i2s_zero_dma_buffer((i2s_port_t)m_i2s_num);
        }
        if(!getChannels() && (ret == -2)) {
             ; // suppress errorcode MAINDATA_UNDERFLOW
        }
        else {
            printDecodeError(ret);
            m_f_playing = false; // seek for new syncword
        }
        if(!bytesDecoded) bytesDecoded = 2;
        return bytesDecoded;
    }
    else{  // ret>=0
        if(f_setDecodeParamsOnce){
            f_setDecodeParamsOnce = false;
            if(m_codec == CODEC_MP3){
                setChannels(MP3GetChannels());
                setSampleRate(MP3GetSampRate());
                setBitsPerSample(MP3GetBitsPerSample());
                setBitrate(MP3GetBitrate());
            }
            if(m_codec == CODEC_AAC || m_codec == CODEC_M4A){
                setChannels(AACGetChannels());
                setSampleRate(AACGetSampRate());
                setBitsPerSample(AACGetBitsPerSample());
                setBitrate(AACGetBitrate());
            }
            if(m_codec == CODEC_FLAC){
                setChannels(FLACGetChannels());
                setSampleRate(FLACGetSampRate());
                setBitsPerSample(FLACGetBitsPerSample());
                setBitrate(FLACGetBitRate());
            }
            showCodecParams();
        }
        if(m_codec == CODEC_MP3){
            m_validSamples = MP3GetOutputSamps() / getChannels();
        }
        if((m_codec == CODEC_AAC) || (m_codec == CODEC_M4A)){
            m_validSamples = AACGetOutputSamps() / getChannels();
        }
        if(m_codec == CODEC_FLAC){
            m_validSamples = FLACGetOutputSamps() / getChannels();
        }
    }
    if(m_codec == CODEC_FLAC && bytesDecoded > 0) {
        const uint32_t measuredBitrate =
            m_flacBitrateMeter.addBytes(millis(), static_cast<uint32_t>(bytesDecoded));
        if(measuredBitrate && audio_bitrate) {
            snprintf(chbuf, sizeof(chbuf), "%lu",
                     static_cast<unsigned long>(measuredBitrate));
            audio_bitrate(chbuf);
        }
    } else if(m_codec != CODEC_FLAC) {
        m_flacBitrateMeter.reset();
    }
    updateBitrate();

    uint32_t decodedSampleRate = 0;
    if(m_codec == CODEC_WAV) decodedSampleRate = getSampleRate();
    if(m_codec == CODEC_MP3) decodedSampleRate = MP3GetSampRate();
    if(m_codec == CODEC_AAC || m_codec == CODEC_M4A)
        decodedSampleRate = AACGetSampRate();
    if(m_codec == CODEC_FLAC) decodedSampleRate = FLACGetSampRate();
    if(m_validSamples > 0 && decodedSampleRate) {
        m_decodedSampleRate.store(decodedSampleRate, std::memory_order_release);
        m_decodedBitRate.store(getBitRate(), std::memory_order_release);
        const DecodedAudioCodec decodedCodec =
            m_codec == CODEC_WAV ? DecodedAudioCodec::Wav :
            m_codec == CODEC_MP3 ? DecodedAudioCodec::Mp3 :
            m_codec == CODEC_AAC ? DecodedAudioCodec::Aac :
            m_codec == CODEC_M4A ? DecodedAudioCodec::M4a :
            m_codec == CODEC_FLAC ? DecodedAudioCodec::Flac :
                                   DecodedAudioCodec::None;
        m_decodedCodec.store(static_cast<uint8_t>(decodedCodec),
                             std::memory_order_release);
    }

    if(m_pcmResumeRemaining.load(std::memory_order_acquire) && m_validSamples > 0) {
        // Decode normally so VBR MP3 and FLAC frames retain their real sample
        // timeline. Prefetched transport bytes are never treated as playhead.
        uint32_t remaining = m_pcmResumeRemaining.load(std::memory_order_relaxed);
        const auto seek = voxone::pcm_resume::consume(
            remaining, m_pcmResumeRate, decodedSampleRate,
            getBitsPerSample(), m_curSample, m_validSamples);
        if(seek == voxone::pcm_resume::Result::Unsupported ||
           m_streamType != ST_WEBFILE) {
            m_pcmResumeFailure.store(1, std::memory_order_release);
            stopSong();
            return bytesDecoded;
        }
        m_pcmResumeRemaining.store(remaining, std::memory_order_release);
        if(seek == voxone::pcm_resume::Result::Skipping) return bytesDecoded;
    }
    if(m_pcmResumeBaseSamples.load(std::memory_order_acquire) &&
       !m_pcmResumeRemaining.load(std::memory_order_acquire) &&
       !m_pcmSamplesWritten.load(std::memory_order_acquire) &&
       m_validSamples > 0) {
        const int16_t firstLeft = m_outBuff[m_curSample * getChannels()];
        const int16_t firstRight = getChannels() == 2
            ? m_outBuff[m_curSample * 2 + 1] : firstLeft;
        Serial.printf("##[RESUME]# reached sample=%lu rate=%lu codec=%u firstL=%d firstR=%d\n",
                      static_cast<unsigned long>(m_pcmResumeBaseSamples.load()),
                      static_cast<unsigned long>(decodedSampleRate),
                      static_cast<unsigned>(m_codec),
                      static_cast<int>(firstLeft), static_cast<int>(firstRight));
    }

    if(audio_process_extern){
        bool continueI2S = false;
        audio_process_extern(m_outBuff, m_validSamples, &continueI2S);
        if(!continueI2S){
            return bytesDecoded;
        }
    }
    const uint32_t pcmSamples = m_validSamples > 0
                                    ? static_cast<uint32_t>(m_validSamples) : 0;
    const bool validPcmFrame = pcmSamples > 0;
    bool pcmFrameWritten = validPcmFrame;
    while(m_validSamples) {
        if(!playChunk()) {
            pcmFrameWritten = false;
            break;
        }
    }
    if(connectionStopRequested()) pcmFrameWritten = false;
    if(pcmFrameWritten) {
        m_pcmFramesWritten.fetch_add(1, std::memory_order_release);
        m_pcmBytesWritten.fetch_add(pcmSamples * sizeof(uint32_t),
                                    std::memory_order_release);
        m_pcmSamplesWritten.fetch_add(pcmSamples, std::memory_order_release);
    }
    if(pcmFrameWritten && m_pcmOutputArmed.exchange(
                              false, std::memory_order_acq_rel))
        m_pcmOutputReady.store(true, std::memory_order_release);
    return bytesDecoded;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::updateBitrate() {
    static uint16_t loop_counter = 0;
    static int old_bitrate = 0;
    static uint64_t sum_bitrate = 0;
    static boolean f_CBR = true; // constant bitrate

    if(m_codec == CODEC_MP3) {setBitrate(MP3GetBitrate()) ;} // if not CBR, bitrate can be changed
    if(m_codec == CODEC_M4A) {setBitrate(AACGetBitrate()) ;} // if not CBR, bitrate can be changed
    if(m_codec == CODEC_AAC) {setBitrate(AACGetBitrate()) ;} // if not CBR, bitrate can be changed
    if(m_codec == CODEC_FLAC){setBitrate(FLACGetBitRate());} // if not CBR, bitrate can be changed
    if(!getBitRate()) return;

    //- - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(m_avr_bitrate == 0) { // first time
        loop_counter = 0;
        old_bitrate = 0;
        sum_bitrate = 0;
        f_CBR = true;
        m_avr_bitrate = getBitRate();
        old_bitrate = getBitRate();
    }
    if(!m_avr_bitrate) return;
    //- - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -

    if(loop_counter < 1000) loop_counter ++;

    if((old_bitrate != getBitRate()) && f_CBR) {
        if(audio_info) audio_info("VBR recognized, audioFileDuration is estimated");
        f_CBR = false; // variable bitrate
    }
    old_bitrate = getBitRate();

    if(!f_CBR) {
        if(loop_counter > 20 && loop_counter < 200) {
            // if VBR: m_avr_bitrate is average of the first values of m_bitrate
            sum_bitrate += getBitRate();
            m_avr_bitrate = sum_bitrate / (loop_counter - 20);
        }
    }
    else {
        if(loop_counter == 2) m_avr_bitrate = getBitRate();
    }
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::printDecodeError(int r) {
    const char *e;

    if(m_codec == CODEC_MP3){
        switch(r){
            case ERR_MP3_NONE:                              e = "NONE";                             break;
            case ERR_MP3_INDATA_UNDERFLOW:                  e = "INDATA_UNDERFLOW";                 break;
            case ERR_MP3_MAINDATA_UNDERFLOW:                e = "MAINDATA_UNDERFLOW";               break;
            case ERR_MP3_FREE_BITRATE_SYNC:                 e = "FREE_BITRATE_SYNC";                break;
            case ERR_MP3_OUT_OF_MEMORY:                     e = "OUT_OF_MEMORY";                    break;
            case ERR_MP3_NULL_POINTER:                      e = "NULL_POINTER";                     break;
            case ERR_MP3_INVALID_FRAMEHEADER:               e = "INVALID_FRAMEHEADER";              break;
            case ERR_MP3_INVALID_SIDEINFO:                  e = "INVALID_SIDEINFO";                 break;
            case ERR_MP3_INVALID_SCALEFACT:                 e = "INVALID_SCALEFACT";                break;
            case ERR_MP3_INVALID_HUFFCODES:                 e = "INVALID_HUFFCODES";                break;
            case ERR_MP3_INVALID_DEQUANTIZE:                e = "INVALID_DEQUANTIZE";               break;
            case ERR_MP3_INVALID_IMDCT:                     e = "INVALID_IMDCT";                    break;
            case ERR_MP3_INVALID_SUBBAND:                   e = "INVALID_SUBBAND";                  break;
            default: e = "ERR_UNKNOWN";
        }
        AUDIO_INFO("MP3 decode error %d : %s", r, e);
     }
    if(m_codec == CODEC_AAC){
        switch(r){
            case ERR_AAC_NONE:                              e = "NONE";                             break;
            case ERR_AAC_INDATA_UNDERFLOW:                  e = "INDATA_UNDERFLOW";                 break;
            case ERR_AAC_NULL_POINTER:                      e = "NULL_POINTER";                     break;
            case ERR_AAC_INVALID_ADTS_HEADER:               e = "INVALID_ADTS_HEADER";              break;
            case ERR_AAC_INVALID_ADIF_HEADER:               e = "INVALID_ADIF_HEADER";              break;
            case ERR_AAC_INVALID_FRAME:                     e = "INVALID_FRAME";                    break;
            case ERR_AAC_MPEG4_UNSUPPORTED:                 e = "MPEG4_UNSUPPORTED";                break;
            case ERR_AAC_CHANNEL_MAP:                       e = "CHANNEL_MAP";                      break;
            case ERR_AAC_SYNTAX_ELEMENT:                    e = "SYNTAX_ELEMENT";                   break;
            case ERR_AAC_DEQUANT:                           e = "DEQUANT";                          break;
            case ERR_AAC_STEREO_PROCESS:                    e = "STEREO_PROCESS";                   break;
            case ERR_AAC_PNS:                               e = "PNS";                              break;
            case ERR_AAC_SHORT_BLOCK_DEINT:                 e = "SHORT_BLOCK_DEINT";                break;
            case ERR_AAC_TNS:                               e = "TNS";                              break;
            case ERR_AAC_IMDCT:                             e = "IMDCT";                            break;
            case ERR_AAC_SBR_INIT:                          e = "SBR_INIT";                         break;
            case ERR_AAC_SBR_BITSTREAM:                     e = "SBR_BITSTREAM";                    break;
            case ERR_AAC_SBR_DATA:                          e = "SBR_DATA";                         break;
            case ERR_AAC_SBR_PCM_FORMAT:                    e = "SBR_PCM_FORMAT";                   break;
            case ERR_AAC_SBR_NCHANS_TOO_HIGH:               e = "SBR_NCHANS_TOO_HIGH";              break;
            case ERR_AAC_SBR_SINGLERATE_UNSUPPORTED:        e = "BR_SINGLERATE_UNSUPPORTED";        break;
            case ERR_AAC_NCHANS_TOO_HIGH:                   e = "NCHANS_TOO_HIGH";                  break;
            case ERR_AAC_RAWBLOCK_PARAMS:                   e = "RAWBLOCK_PARAMS";                  break;
            default: e = "ERR_UNKNOWN";
        }
        AUDIO_INFO("AAC decode error %d : %s", r, e);
    }
    if(m_codec == CODEC_FLAC){
        switch(r){
            case ERR_FLAC_NONE:                             e = "NONE";                             break;
            case ERR_FLAC_BLOCKSIZE_TOO_BIG:                e = "BLOCKSIZE TOO BIG";                break;
            case ERR_FLAC_RESERVED_BLOCKSIZE_UNSUPPORTED:   e = "Reserved Blocksize unsupported";   break;
            case ERR_FLAC_SYNC_CODE_NOT_FOUND:              e = "SYNC CODE NOT FOUND";              break;
            case ERR_FLAC_UNKNOWN_CHANNEL_ASSIGNMENT:       e = "UNKNOWN CHANNEL ASSIGNMENT";       break;
            case ERR_FLAC_RESERVED_CHANNEL_ASSIGNMENT:      e = "RESERVED CHANNEL ASSIGNMENT";      break;
            case ERR_FLAC_RESERVED_SUB_TYPE:                e = "RESERVED SUB TYPE";                break;
            case ERR_FLAC_PREORDER_TOO_BIG:                 e = "PREORDER TOO BIG";                 break;
            case ERR_FLAC_RESERVED_RESIDUAL_CODING:         e = "RESERVED RESIDUAL CODING";         break;
            case ERR_FLAC_WRONG_RICE_PARTITION_NR:          e = "WRONG RICE PARTITION NR";          break;
            case ERR_FLAC_BITS_PER_SAMPLE_TOO_BIG:          e = "BITS PER SAMPLE > 16";             break;
            case ERR_FLAC_BITREADER_UNDERFLOW:              e = "BITREADER INPUT EXHAUSTED";         break;
            case ERR_FLAG_BITS_PER_SAMPLE_UNKNOWN:          e = "BITS PER SAMPLE UNKNOWN";          break;
            default: e = "ERR_UNKNOWN";
        }
        AUDIO_INFO("FLAC decode error %d : %s", r, e);
    }
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::setPinout(uint8_t BCLK, uint8_t LRC, uint8_t DOUT, int8_t DIN, int8_t MCK) {
    if (!m_f_i2sInstalled) return false;
    m_pin_config.bck_io_num   = BCLK;
    m_pin_config.ws_io_num    = LRC; //  wclk
    m_pin_config.data_out_num = DOUT;
    m_pin_config.data_in_num  = DIN;
#if(ESP_IDF_VERSION_MAJOR >= 4 && ESP_IDF_VERSION_MINOR >= 4) || defined(ESP_ARDUINO_3)
    m_pin_config.mck_io_num   = MCK;
#endif
    const esp_err_t result = i2s_set_pin((i2s_port_t) m_i2s_num, &m_pin_config);
    return (result == ESP_OK);
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::setSampleRate(uint32_t sampRate) {
    if(!sampRate) sampRate = 16000; // fuse, if there is no value -> set default #209
    if (radioCanUseI2S()) {
        voxone::i2s_output::Guard outputGuard(kI2SOutputLockWait);
        if(!outputGuard) {
            log_e("I2S sample-rate lock timeout");
            return false;
        }
        if(radioCanUseI2S()) {
            const esp_err_t error = i2s_set_sample_rates(
                (i2s_port_t)m_i2s_num, sampRate);
            if(error != ESP_OK) {
                log_e("i2s_set_sample_rates(%lu) failed: %d",
                      static_cast<unsigned long>(sampRate), error);
                return false;
            }
        }
        // Publish while still holding the same guard as the PCM consumer.
        m_sampleRate.store(sampRate, std::memory_order_relaxed);
    } else {
        m_sampleRate.store(sampRate, std::memory_order_relaxed);
    }
    return true;
}
uint32_t Audio::getSampleRate(){
    return m_sampleRate.load(std::memory_order_relaxed);
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::setBitsPerSample(int bits) {
    if((bits != 16) && (bits != 8)) return false;
    m_bitsPerSample = bits;
    return true;
}
uint8_t Audio::getBitsPerSample(){
    return m_bitsPerSample;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::setChannels(int ch) {
    if((ch < 1) || (ch > 2)) return false;
    m_channels = ch;
    return true;
}
uint8_t Audio::getChannels(){
    if (m_channels == 0) {    // this should not happen! #209
        m_channels = 2;
    }
    return m_channels;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::setBitrate(int br){
    m_bitRate = br;
    if(br)return true;
    return false;
}
uint32_t Audio::getBitRate(bool avg){
    if (avg)
        return m_avr_bitrate;
    return m_bitRate;
}
//---------------------------------------------------------------------------------------------------------------------
bool Audio::playSample(int16_t sample[2]) {
    // The producer can publish STOP while this frame is being written.
    // Drain the remainder without touching I2S; loopTask owns cleanup.
    if (connectionStopRequested()) return true;
    if (!radioCanUseI2S()) return true;

    if (getBitsPerSample() == 8) { // Upsample from unsigned 8 bits to signed 16 bits
        sample[LEFTCHANNEL]  = ((sample[LEFTCHANNEL]  & 0xff) -128) << 8;
        sample[RIGHTCHANNEL] = ((sample[RIGHTCHANNEL] & 0xff) -128) << 8;
    }

    sample[LEFTCHANNEL]  = sample[LEFTCHANNEL]  >> 1; // half Vin so we can boost up to 6dB in filters
    sample[RIGHTCHANNEL] = sample[RIGHTCHANNEL] >> 1;

    // Filterchain, can commented out if not used
    sample = IIR_filterChain0(sample);
    sample = IIR_filterChain1(sample);
    sample = IIR_filterChain2(sample);
    //-------------------------------------------
    _computeVUlevel(sample);
    uint32_t s32 = Gain(sample); // vosample2lume;

    if(m_f_internalDAC) {
        s32 += 0x80008000;
    }
    m_i2s_bytesWritten = 0;
    esp_err_t err = i2s_write((i2s_port_t) m_i2s_num, (const char*) &s32, sizeof(uint32_t), &m_i2s_bytesWritten, 100);
    if(err != ESP_OK) {
        log_e("ESP32 Errorcode %i", err);
        return false;
    }
    if(m_i2s_bytesWritten < 4) {
        log_e("Can't stuff any more in I2S..."); // increase waitingtime or outputbuffer
        return false;
    }
    return true;
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::setTone(int8_t gainLowPass, int8_t gainBandPass, int8_t gainHighPass){
    // see https://www.earlevel.com/main/2013/10/13/biquad-calculator-v2/
    // values can be between -40 ... +6 (dB)

    const uint32_t tone = static_cast<uint32_t>(gainLowPass + 128) |
        (static_cast<uint32_t>(gainBandPass + 128) << 8) |
        (static_cast<uint32_t>(gainHighPass + 128) << 16);
    m_requestedTone.store(tone, std::memory_order_relaxed);
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::applyPendingAudioParameters() {
    // Only the serialized PCM consumer touches coefficients and filter history.
    // No Config/NVS lock, allocation, publication retry or per-sample lock.
    // Calculate only on change, before processing the block. Doing this here
    // also pairs Tone with the current I2S sample rate, never a producer's stale
    // sample-rate snapshot. Existing filter equations and history are retained:
    // clearing history on EQ changes causes clicks.
    const uint32_t tone = m_requestedTone.load(std::memory_order_relaxed);
    const uint32_t rate = getSampleRate();
    if(tone != m_appliedTone || rate != m_filterSampleRate) {
        IIR_calculateCoefficients(
            static_cast<int8_t>(static_cast<int>(tone & 0xff) - 128),
            static_cast<int8_t>(static_cast<int>((tone >> 8) & 0xff) - 128),
            static_cast<int8_t>(static_cast<int>((tone >> 16) & 0xff) - 128), rate);
        m_appliedTone = tone;
        m_filterSampleRate = rate;
    }
    m_balance = m_requestedBalance.load(std::memory_order_relaxed);
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::forceMono(bool m) { // #100 mono option
    m_f_forceMono = m; // false stereo, true mono
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::setBalance(int8_t bal){ // bal -16...16
    if(bal < -16) bal = -16;
    if(bal >  16) bal =  16;
    m_requestedBalance.store(bal, std::memory_order_relaxed);
}
//---------------------------------------------------------------------------------------------------------------------
void Audio::setVolume(uint8_t vol) { // vol 22 steps, 0...21
    if(vol > 254) vol = 254;
    m_vol.store(vol, std::memory_order_relaxed);
}
//---------------------------------------------------------------------------------------------------------------------
int32_t Audio::Gain(int16_t s[2]) {
    const voxone::audio_balance::StereoGain gain =
        voxone::audio_balance::calculateStereoGain(
            m_vol.load(std::memory_order_relaxed), m_balance);
    return voxone::audio_balance::applyStereoGain(
        s[LEFTCHANNEL], s[RIGHTCHANNEL], gain);
}
//---------------------------------------------------------------------------------------------------------------------
uint32_t Audio::inBufferFilled() {
    // current audio input buffer fillsize in bytes
    return InBuff.bufferFilled();
}
//---------------------------------------------------------------------------------------------------------------------
//            ***     D i g i t a l   b i q u a d r a t i c     f i l t e r     ***
//---------------------------------------------------------------------------------------------------------------------
void Audio::IIR_calculateCoefficients(int8_t G0, int8_t G1, int8_t G2, uint32_t sampleRate){  // Infinite Impulse Response (IIR) filters

    // G1 - gain low shelf   set between -40 ... +6 dB
    // G2 - gain peakEQ      set between -40 ... +6 dB
    // G3 - gain high shelf  set between -40 ... +6 dB
    // https://www.earlevel.com/main/2012/11/26/biquad-c-source-code/

    if(sampleRate < 1000) return;  // fuse

// - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -

    if(G0 < -40) G0 = -40;      // -40dB -> Vin*0.01
    if(G0 > 6) G0 = 6;          // +6dB -> Vin*2
    if(G1 < -40) G1 = -40;
    if(G1 > 6) G1 = 6;
    if(G2 < -40) G2 = -40;
    if(G2 > 6) G2 = 6;

    const float FcLS   =   80;  // Frequency LowShelf[Hz] //500
    const float FcPKEQ = 3000;  // Frequency PeakEQ[Hz]
    const float FcHS   = 6000;  // Frequency HighShelf[Hz]

    float K, norm, Q, Fc, V ;

    // LOWSHELF
    Fc = (float)FcLS / (float)sampleRate; // Cutoff frequency
    K = tanf((float)PI * Fc);
    V = powf(10, fabs(G0) / 20.0);

    if (G0 >= 0) {  // boost
        norm = 1 / (1 + sqrtf(2) * K + K * K);
        m_filter[LOWSHELF].a0 = (1 + sqrtf(2*V) * K + V * K * K) * norm;
        m_filter[LOWSHELF].a1 = 2 * (V * K * K - 1) * norm;
        m_filter[LOWSHELF].a2 = (1 - sqrtf(2*V) * K + V * K * K) * norm;
        m_filter[LOWSHELF].b1 = 2 * (K * K - 1) * norm;
        m_filter[LOWSHELF].b2 = (1 - sqrtf(2) * K + K * K) * norm;
    }
    else {          // cut
        norm = 1 / (1 + sqrtf(2*V) * K + V * K * K);
        m_filter[LOWSHELF].a0 = (1 + sqrtf(2) * K + K * K) * norm;
        m_filter[LOWSHELF].a1 = 2 * (K * K - 1) * norm;
        m_filter[LOWSHELF].a2 = (1 - sqrtf(2) * K + K * K) * norm;
        m_filter[LOWSHELF].b1 = 2 * (V * K * K - 1) * norm;
        m_filter[LOWSHELF].b2 = (1 - sqrtf(2*V) * K + V * K * K) * norm;
    }

    // PEAK EQ
    Fc = (float)FcPKEQ / (float)sampleRate; // Cutoff frequency
    K = tanf((float)PI * Fc);
    V = powf(10, fabs(G1) / 20.0);
    Q = 2.5; // Quality factor
    if (G1 >= 0) { // boost
        norm = 1 / (1 + 1/Q * K + K * K);
        m_filter[PEAKEQ].a0 = (1 + V/Q * K + K * K) * norm;
        m_filter[PEAKEQ].a1 = 2 * (K * K - 1) * norm;
        m_filter[PEAKEQ].a2 = (1 - V/Q * K + K * K) * norm;
        m_filter[PEAKEQ].b1 = m_filter[PEAKEQ].a1;
        m_filter[PEAKEQ].b2 = (1 - 1/Q * K + K * K) * norm;
    }
    else {    // cut
        norm = 1 / (1 + V/Q * K + K * K);
        m_filter[PEAKEQ].a0 = (1 + 1/Q * K + K * K) * norm;
        m_filter[PEAKEQ].a1 = 2 * (K * K - 1) * norm;
        m_filter[PEAKEQ].a2 = (1 - 1/Q * K + K * K) * norm;
        m_filter[PEAKEQ].b1 = m_filter[PEAKEQ].a1;
        m_filter[PEAKEQ].b2 = (1 - V/Q * K + K * K) * norm;
    }

    // HIGHSHELF
    Fc = (float)FcHS / (float)sampleRate; // Cutoff frequency
    K = tanf((float)PI * Fc);
    V = powf(10, fabs(G2) / 20.0);
    if (G2 >= 0) {  // boost
        norm = 1 / (1 + sqrtf(2) * K + K * K);
        m_filter[HIFGSHELF].a0 = (V + sqrtf(2*V) * K + K * K) * norm;
        m_filter[HIFGSHELF].a1 = 2 * (K * K - V) * norm;
        m_filter[HIFGSHELF].a2 = (V - sqrtf(2*V) * K + K * K) * norm;
        m_filter[HIFGSHELF].b1 = 2 * (K * K - 1) * norm;
        m_filter[HIFGSHELF].b2 = (1 - sqrtf(2) * K + K * K) * norm;
    }
    else {
        norm = 1 / (V + sqrtf(2*V) * K + K * K);
        m_filter[HIFGSHELF].a0 = (1 + sqrtf(2) * K + K * K) * norm;
        m_filter[HIFGSHELF].a1 = 2 * (K * K - 1) * norm;
        m_filter[HIFGSHELF].a2 = (1 - sqrtf(2) * K + K * K) * norm;
        m_filter[HIFGSHELF].b1 = 2 * (K * K - V) * norm;
        m_filter[HIFGSHELF].b2 = (V - sqrtf(2*V) * K + K * K) * norm;
    }

//    log_i("LS a0=%f, a1=%f, a2=%f, b1=%f, b2=%f", m_filter[0].a0, m_filter[0].a1, m_filter[0].a2,
//                                                  m_filter[0].b1, m_filter[0].b2);
//    log_i("EQ a0=%f, a1=%f, a2=%f, b1=%f, b2=%f", m_filter[1].a0, m_filter[1].a1, m_filter[1].a2,
//                                                  m_filter[1].b1, m_filter[1].b2);
//    log_i("HS a0=%f, a1=%f, a2=%f, b1=%f, b2=%f", m_filter[2].a0, m_filter[2].a1, m_filter[2].a2,
//                                                  m_filter[2].b1, m_filter[2].b2);
}
//---------------------------------------------------------------------------------------------------------------------
int16_t* Audio::IIR_filterChain0(int16_t iir_in[2], bool clear){  // Infinite Impulse Response (IIR) filters

    uint8_t z1 = 0, z2 = 1;
    enum: uint8_t {in = 0, out = 1};
    float inSample[2];
    float outSample[2];
    static int16_t iir_out[2];

    if(clear){
        memset(m_filterBuff, 0, sizeof(m_filterBuff));            // zero IIR filterbuffer
        iir_out[0] = 0;
        iir_out[1] = 0;
        iir_in[0]  = 0;
        iir_in[1]  = 0;
    }

    inSample[LEFTCHANNEL]  = (float)(iir_in[LEFTCHANNEL]);
    inSample[RIGHTCHANNEL] = (float)(iir_in[RIGHTCHANNEL]);

    outSample[LEFTCHANNEL] =   m_filter[0].a0  * inSample[LEFTCHANNEL]
                             + m_filter[0].a1  * m_filterBuff[0][z1][in] [LEFTCHANNEL]
                             + m_filter[0].a2  * m_filterBuff[0][z2][in] [LEFTCHANNEL]
                             - m_filter[0].b1  * m_filterBuff[0][z1][out][LEFTCHANNEL]
                             - m_filter[0].b2  * m_filterBuff[0][z2][out][LEFTCHANNEL];

    m_filterBuff[0][z2][in] [LEFTCHANNEL]  = m_filterBuff[0][z1][in][LEFTCHANNEL];
    m_filterBuff[0][z1][in] [LEFTCHANNEL]  = inSample[LEFTCHANNEL];
    m_filterBuff[0][z2][out][LEFTCHANNEL]  = m_filterBuff[0][z1][out][LEFTCHANNEL];
    m_filterBuff[0][z1][out][LEFTCHANNEL]  = outSample[LEFTCHANNEL];
    iir_out[LEFTCHANNEL] = (int16_t)outSample[LEFTCHANNEL];


    outSample[RIGHTCHANNEL] =  m_filter[0].a0 * inSample[RIGHTCHANNEL]
                             + m_filter[0].a1 * m_filterBuff[0][z1][in] [RIGHTCHANNEL]
                             + m_filter[0].a2 * m_filterBuff[0][z2][in] [RIGHTCHANNEL]
                             - m_filter[0].b1 * m_filterBuff[0][z1][out][RIGHTCHANNEL]
                             - m_filter[0].b2 * m_filterBuff[0][z2][out][RIGHTCHANNEL];

    m_filterBuff[0][z2][in] [RIGHTCHANNEL] = m_filterBuff[0][z1][in][RIGHTCHANNEL];
    m_filterBuff[0][z1][in] [RIGHTCHANNEL] = inSample[RIGHTCHANNEL];
    m_filterBuff[0][z2][out][RIGHTCHANNEL] = m_filterBuff[0][z1][out][RIGHTCHANNEL];
    m_filterBuff[0][z1][out][RIGHTCHANNEL] = outSample[RIGHTCHANNEL];
    iir_out[RIGHTCHANNEL] = (int16_t) outSample[RIGHTCHANNEL];

    return iir_out;
}
//---------------------------------------------------------------------------------------------------------------------
int16_t* Audio::IIR_filterChain1(int16_t iir_in[2], bool clear){  // Infinite Impulse Response (IIR) filters

    uint8_t z1 = 0, z2 = 1;
    enum: uint8_t {in = 0, out = 1};
    float inSample[2];
    float outSample[2];
    static int16_t iir_out[2];

    if(clear){
        memset(m_filterBuff, 0, sizeof(m_filterBuff));            // zero IIR filterbuffer
        iir_out[0] = 0;
        iir_out[1] = 0;
        iir_in[0]  = 0;
        iir_in[1]  = 0;
    }

    inSample[LEFTCHANNEL]  = (float)(iir_in[LEFTCHANNEL]);
    inSample[RIGHTCHANNEL] = (float)(iir_in[RIGHTCHANNEL]);

    outSample[LEFTCHANNEL] =   m_filter[1].a0  * inSample[LEFTCHANNEL]
                             + m_filter[1].a1  * m_filterBuff[1][z1][in] [LEFTCHANNEL]
                             + m_filter[1].a2  * m_filterBuff[1][z2][in] [LEFTCHANNEL]
                             - m_filter[1].b1  * m_filterBuff[1][z1][out][LEFTCHANNEL]
                             - m_filter[1].b2  * m_filterBuff[1][z2][out][LEFTCHANNEL];

    m_filterBuff[1][z2][in] [LEFTCHANNEL]  = m_filterBuff[1][z1][in][LEFTCHANNEL];
    m_filterBuff[1][z1][in] [LEFTCHANNEL]  = inSample[LEFTCHANNEL];
    m_filterBuff[1][z2][out][LEFTCHANNEL]  = m_filterBuff[1][z1][out][LEFTCHANNEL];
    m_filterBuff[1][z1][out][LEFTCHANNEL]  = outSample[LEFTCHANNEL];
    iir_out[LEFTCHANNEL] = (int16_t)outSample[LEFTCHANNEL];


    outSample[RIGHTCHANNEL] =  m_filter[1].a0 * inSample[RIGHTCHANNEL]
                             + m_filter[1].a1 * m_filterBuff[1][z1][in] [RIGHTCHANNEL]
                             + m_filter[1].a2 * m_filterBuff[1][z2][in] [RIGHTCHANNEL]
                             - m_filter[1].b1 * m_filterBuff[1][z1][out][RIGHTCHANNEL]
                             - m_filter[1].b2 * m_filterBuff[1][z2][out][RIGHTCHANNEL];

    m_filterBuff[1][z2][in] [RIGHTCHANNEL] = m_filterBuff[1][z1][in][RIGHTCHANNEL];
    m_filterBuff[1][z1][in] [RIGHTCHANNEL] = inSample[RIGHTCHANNEL];
    m_filterBuff[1][z2][out][RIGHTCHANNEL] = m_filterBuff[1][z1][out][RIGHTCHANNEL];
    m_filterBuff[1][z1][out][RIGHTCHANNEL] = outSample[RIGHTCHANNEL];
    iir_out[RIGHTCHANNEL] = (int16_t) outSample[RIGHTCHANNEL];

    return iir_out;
}
//---------------------------------------------------------------------------------------------------------------------
int16_t* Audio::IIR_filterChain2(int16_t iir_in[2], bool clear){  // Infinite Impulse Response (IIR) filters

    uint8_t z1 = 0, z2 = 1;
    enum: uint8_t {in = 0, out = 1};
    float inSample[2];
    float outSample[2];
    static int16_t iir_out[2];

    if(clear){
        memset(m_filterBuff, 0, sizeof(m_filterBuff));            // zero IIR filterbuffer
        iir_out[0] = 0;
        iir_out[1] = 0;
        iir_in[0]  = 0;
        iir_in[1]  = 0;
    }

    inSample[LEFTCHANNEL]  = (float)(iir_in[LEFTCHANNEL]);
    inSample[RIGHTCHANNEL] = (float)(iir_in[RIGHTCHANNEL]);

    outSample[LEFTCHANNEL] =   m_filter[2].a0  * inSample[LEFTCHANNEL]
                             + m_filter[2].a1  * m_filterBuff[2][z1][in] [LEFTCHANNEL]
                             + m_filter[2].a2  * m_filterBuff[2][z2][in] [LEFTCHANNEL]
                             - m_filter[2].b1  * m_filterBuff[2][z1][out][LEFTCHANNEL]
                             - m_filter[2].b2  * m_filterBuff[2][z2][out][LEFTCHANNEL];

    m_filterBuff[2][z2][in] [LEFTCHANNEL]  = m_filterBuff[2][z1][in][LEFTCHANNEL];
    m_filterBuff[2][z1][in] [LEFTCHANNEL]  = inSample[LEFTCHANNEL];
    m_filterBuff[2][z2][out][LEFTCHANNEL]  = m_filterBuff[2][z1][out][LEFTCHANNEL];
    m_filterBuff[2][z1][out][LEFTCHANNEL]  = outSample[LEFTCHANNEL];
    iir_out[LEFTCHANNEL] = (int16_t)outSample[LEFTCHANNEL];


    outSample[RIGHTCHANNEL] =  m_filter[2].a0 * inSample[RIGHTCHANNEL]
                             + m_filter[2].a1 * m_filterBuff[2][z1][in] [RIGHTCHANNEL]
                             + m_filter[2].a2 * m_filterBuff[2][z2][in] [RIGHTCHANNEL]
                             - m_filter[2].b1 * m_filterBuff[2][z1][out][RIGHTCHANNEL]
                             - m_filter[2].b2 * m_filterBuff[2][z2][out][RIGHTCHANNEL];

    m_filterBuff[2][z2][in] [RIGHTCHANNEL] = m_filterBuff[2][z1][in][RIGHTCHANNEL];
    m_filterBuff[2][z1][in] [RIGHTCHANNEL] = inSample[RIGHTCHANNEL];
    m_filterBuff[2][z2][out][RIGHTCHANNEL] = m_filterBuff[2][z1][out][RIGHTCHANNEL];
    m_filterBuff[2][z1][out][RIGHTCHANNEL] = outSample[RIGHTCHANNEL];
    iir_out[RIGHTCHANNEL] = (int16_t) outSample[RIGHTCHANNEL];

    return iir_out;
}
//----------------------------------------------------------------------------------------------------------------------
//    W E B S T R E A M  -  H E L P   F U N C T I O N S
//----------------------------------------------------------------------------------------------------------------------
uint16_t Audio::readMetadata(uint16_t maxBytes, bool first) {

    static uint16_t pos_ml = 0;                          // determines the current position in metaline
    static uint16_t metalen = 0;
    uint16_t res = 0;
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(first){
        pos_ml = 0;
        metalen = 0;
        return 0;
    }
    // - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - -
    if(!maxBytes) return 0;  // guard

    if(!metalen) {
        int b = readClient();   // First byte of metadata?
        if(b < 0) return 0;
        metalen = b * 16 ;                              // New count for metadata including length byte
        if(metalen > 512){
            AUDIO_INFO("Metadata block to long! Skipping all Metadata from now on.");
            m_f_metadata = false;                        // expect stream without metadata
            return 1;
        }
        pos_ml = 0; chbuf[pos_ml] = 0;                   // Prepare for new line
        res = 1;
    }
    if(!metalen) {m_metacount = m_metaint; return res;} // metalen is 0
    const uint16_t budget = maxBytes > res ? maxBytes - res : 0;
    uint16_t a = readClientBytes(&chbuf[pos_ml], min((uint16_t)(metalen - pos_ml), budget));
    res += a;
    pos_ml += a;
    if(pos_ml == metalen) {
        chbuf[pos_ml] = '\0';
        if(strlen(chbuf)) {                             // Any info present?
            // metaline contains artist and song name.  For example:
            // "StreamTitle='Don McLean - American Pie';StreamUrl='';"
            // Sometimes it is just other info like:
            // "StreamTitle='60s 03 05 Magic60s';StreamUrl='';"
            // Isolate the StreamTitle, remove leading and trailing quotes if present.
            if(m_f_Log) log_i("metaline %s", chbuf);
            latinToUTF8(chbuf, sizeof(chbuf)); // convert to UTF-8 if necessary
            int pos = indexOf(chbuf, "song_spot", 0);    // remove some irrelevant infos
            if(pos > 3) {                                // e.g. song_spot="T" MediaBaseId="0" itunesTrackId="0"
                chbuf[pos] = 0;
            }
            showstreamtitle(chbuf);   // Show artist and title if present in metadata
        }
        m_metacount = m_metaint;
        metalen = 0;
        pos_ml = 0;
    }
    return res;
}
//----------------------------------------------------------------------------------------------------------------------
size_t Audio::chunkedDataTransfer(uint8_t* bytes){
    static const uint16_t maxLineLength = 128;
    static const uint32_t timeout = 2000;
    if(bytes) *bytes = 0;

    if(m_chunkState == CHUNK_DONE || m_chunkState == CHUNK_ERROR) return 0;
    if(m_chunkState == CHUNK_PAYLOAD) {
        if(m_chunkcount) return m_chunkcount;
        m_chunkState = CHUNK_PAYLOAD_CR;
    }

    const auto fail = [this](const char* reason) -> size_t {
        log_e("chunked transfer error: %s", reason);
        m_chunkState = CHUNK_ERROR;
        m_chunkcount = 0;
        setDatamode(AUDIO_NONE);
        stopSong();
        return 0;
    };
    const auto finish = [this]() -> size_t {
        m_chunkState = CHUNK_DONE;
        m_chunkcount = 0;
        setDatamode(AUDIO_NONE);
        return 0;
    };
    uint32_t lastProgress = millis();

    while(true){
        int b = readClient();
        if(b < 0) {
            if(m_chunkState == CHUNK_TRAILER_START && !_client->available()) return finish();
            if((uint32_t)(millis() - lastProgress) >= timeout) return fail("timeout");
            continue;
        }
        lastProgress = millis();
        if(bytes && *bytes != UINT8_MAX) ++(*bytes);

        switch(m_chunkState) {
            case CHUNK_SIZE: {
                uint8_t value;
                if(b >= '0' && b <= '9') value = b - '0';
                else if(b >= 'A' && b <= 'F') value = b - 'A' + 10;
                else if(b >= 'a' && b <= 'f') value = b - 'a' + 10;
                else if(b == ';' && m_chunkHasDigits) {m_chunkState = CHUNK_EXTENSION; break;}
                else if(b == '\r' && m_chunkHasDigits) {m_chunkState = CHUNK_SIZE_LF; break;}
                else return fail("invalid size");

                if(m_chunkcount > (UINT32_MAX - value) / 16U) return fail("size overflow");
                m_chunkcount = m_chunkcount * 16U + value;
                m_chunkHasDigits = true;
                if(++m_chunkLineLength > maxLineLength) return fail("size line too long");
                break;
            }
            case CHUNK_EXTENSION:
                if(b == '\r') m_chunkState = CHUNK_SIZE_LF;
                else {
                    if(b == '\n' || (b < 0x20 && b != '\t') || b == 0x7f)
                        return fail("invalid extension");
                    if(++m_chunkLineLength > maxLineLength) return fail("extension too long");
                }
                break;
            case CHUNK_SIZE_LF:
                if(b != '\n') return fail("missing LF after size");
                m_chunkLineLength = 0;
                m_chunkHasDigits = false;
                if(m_chunkcount) {
                    m_chunkState = CHUNK_PAYLOAD;
                    if(m_f_Log) log_i("chunksize %u", m_chunkcount);
                    return m_chunkcount;
                }
                m_chunkState = CHUNK_TRAILER_START;
                if(!_client->available()) return finish();
                break;
            case CHUNK_PAYLOAD_CR:
                if(b != '\r') return fail("missing CR after payload");
                m_chunkState = CHUNK_PAYLOAD_LF;
                break;
            case CHUNK_PAYLOAD_LF:
                if(b != '\n') return fail("missing LF after payload");
                m_chunkState = CHUNK_SIZE;
                m_chunkcount = 0;
                m_chunkLineLength = 0;
                m_chunkHasDigits = false;
                break;
            case CHUNK_TRAILER_START:
                if(b == '\r') m_chunkState = CHUNK_TRAILER_FINAL_LF;
                else {
                    if(b == '\n' || b < 0x21 || b == 0x7f) return fail("invalid trailer");
                    m_chunkLineLength = 1;
                    m_chunkState = CHUNK_TRAILER;
                }
                break;
            case CHUNK_TRAILER:
                if(b == '\r') m_chunkState = CHUNK_TRAILER_LF;
                else {
                    if(b == '\n' || (b < 0x20 && b != '\t') || b == 0x7f)
                        return fail("invalid trailer");
                    if(++m_chunkLineLength > maxLineLength) return fail("trailer too long");
                }
                break;
            case CHUNK_TRAILER_LF:
                if(b != '\n') return fail("missing LF after trailer");
                m_chunkLineLength = 0;
                m_chunkState = CHUNK_TRAILER_START;
                break;
            case CHUNK_TRAILER_FINAL_LF:
                if(b != '\n') return fail("missing final LF");
                return finish();
            case CHUNK_PAYLOAD:
            case CHUNK_DONE:
            case CHUNK_ERROR:
                return fail("invalid state");
        }
    }
}
//----------------------------------------------------------------------------------------------------------------------
bool Audio::readID3V1Tag(){
    // this is an V1.x id3tag after an audio block, ID3 v1 tags are ASCII
    // Version 1.x is a fixed size at the end of the file (128 bytes) after a <TAG> keyword.
    if(m_codec != CODEC_MP3) return false;
    if(InBuff.bufferFilled() == 128 && startsWith((const char*)InBuff.getReadPtr(), "TAG")){ // maybe a V1.x TAG
        char title[31];
        memcpy(title,   InBuff.getReadPtr() + 3 +  0,  30);  title[30]  = '\0'; latinToUTF8(title, sizeof(title));
        char artist[31];
        memcpy(artist,  InBuff.getReadPtr() + 3 + 30,  30); artist[30]  = '\0'; latinToUTF8(artist, sizeof(artist));
        char album[31];
        memcpy(album,   InBuff.getReadPtr() + 3 + 60,  30);  album[30]  = '\0'; latinToUTF8(album, sizeof(album));
        char year[5];
        memcpy(year,    InBuff.getReadPtr() + 3 + 90,   4);  year[4]    = '\0'; latinToUTF8(year, sizeof(year));
        char comment[31];
        memcpy(comment, InBuff.getReadPtr() + 3 + 94,  30); comment[30] = '\0'; latinToUTF8(comment, sizeof(comment));
        uint8_t zeroByte = *(InBuff.getReadPtr() + 125);
        uint8_t track    = *(InBuff.getReadPtr() + 126);
        uint8_t genre    = *(InBuff.getReadPtr() + 127);
        if(zeroByte) {AUDIO_INFO("ID3 version: 1");} //[2]
        else         {AUDIO_INFO("ID3 Version 1.1");}
        if(strlen(title))  {sprintf(chbuf, "Title: %s",        title);   if(audio_id3data) audio_id3data(chbuf);}
        if(strlen(artist)) {sprintf(chbuf, "Artist: %s",       artist);  if(audio_id3data) audio_id3data(chbuf);}
        if(strlen(album))  {sprintf(chbuf, "Album: %s",        album);   if(audio_id3data) audio_id3data(chbuf);}
        if(strlen(year))   {sprintf(chbuf, "Year: %s",         year);    if(audio_id3data) audio_id3data(chbuf);}
        if(strlen(comment)){sprintf(chbuf, "Comment: %s",      comment); if(audio_id3data) audio_id3data(chbuf);}
        if(zeroByte == 0)  {sprintf(chbuf, "Track Number: %d", track);   if(audio_id3data) audio_id3data(chbuf);}
        if(genre < 192)    {sprintf(chbuf, "Genre: %d",        genre);   if(audio_id3data) audio_id3data(chbuf);} //[1]
        return true;
    }
    if(InBuff.bufferFilled() == 227 && startsWith((const char*)InBuff.getReadPtr(), "TAG+")){ // ID3V1EnhancedTAG
        AUDIO_INFO("ID3 version: 1 - Enhanced TAG");
        char title[61];
        memcpy(title,   InBuff.getReadPtr() + 4 +   0,  60);  title[60] = '\0'; latinToUTF8(title, sizeof(title));
        char artist[61];
        memcpy(artist,  InBuff.getReadPtr() + 4 +  60,  60); artist[60] = '\0'; latinToUTF8(artist, sizeof(artist));
        char album[61];
        memcpy(album,   InBuff.getReadPtr() + 4 + 120,  60);  album[60] = '\0'; latinToUTF8(album, sizeof(album));
        // one byte "speed" 0=unset, 1=slow, 2= medium, 3=fast, 4=hardcore
        char genre[31];
        memcpy(genre,   InBuff.getReadPtr() + 5 + 180,  30);  genre[30] = '\0'; latinToUTF8(genre, sizeof(genre));
        // six bytes "start-time", the start of the music as mmm:ss
        // six bytes "end-time",   the end of the music as mmm:ss
        if(strlen(title))  {sprintf(chbuf, "Title: %s",  title);  if(audio_id3data) audio_id3data(chbuf);}
        if(strlen(artist)) {sprintf(chbuf, "Artist: %s", artist); if(audio_id3data) audio_id3data(chbuf);}
        if(strlen(album))  {sprintf(chbuf, "Album: %s",  album);  if(audio_id3data) audio_id3data(chbuf);}
        if(strlen(genre))  {sprintf(chbuf, "Genre: %s",  genre);  if(audio_id3data) audio_id3data(chbuf);}
        return true;
    }
    return false;
    // [1] https://en.wikipedia.org/wiki/List_of_ID3v1_Genres
    // [2] https://en.wikipedia.org/wiki/ID3#ID3v1_and_ID3v1.1[5]
}
//----------------------------------------------------------------------------------------------------------------------
void Audio::slowStreamDetection(uint32_t inBuffFilled, uint32_t maxFrameSize){
    static uint32_t tmr_1s   = millis(); // timer 1 sec
    static bool     f_tmr_1s = false;
    static uint8_t  cnt_slow = 0;
    if(tmr_1s + 1000 < millis()) {f_tmr_1s = true; tmr_1s = millis();}
    if(m_codec == CODEC_WAV)  maxFrameSize /= 4;
    if(m_codec == CODEC_FLAC) maxFrameSize /= 2;
    if(inBuffFilled < maxFrameSize){
        cnt_slow ++;
        if(f_tmr_1s) {
            if(cnt_slow > 50) AUDIO_INFO("slow stream, dropouts are possible");
            f_tmr_1s = false;
            cnt_slow = 0;
        }
    }
    else cnt_slow = 0;
}
