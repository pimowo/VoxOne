#ifndef VOXONE_AUDIO_PCM_TELEMETRY_H
#define VOXONE_AUDIO_PCM_TELEMETRY_H

#include <stdint.h>

enum class DecodedAudioCodec : uint8_t {
  None = 0,
  Wav,
  Mp3,
  Aac,
  M4a,
  Flac,
};

struct AudioPcmTelemetry {
  AudioPcmTelemetry(DecodedAudioCodec codecValue = DecodedAudioCodec::None,
                    uint32_t bitrateValue = 0,
                    uint32_t sampleRateValue = 0,
                    uint32_t framesValue = 0,
                    uint32_t bytesValue = 0)
      : codec(codecValue), bitrate(bitrateValue), sampleRate(sampleRateValue),
        framesWritten(framesValue), bytesWritten(bytesValue) {}

  DecodedAudioCodec codec;
  uint32_t bitrate;
  uint32_t sampleRate;
  uint32_t framesWritten;
  uint32_t bytesWritten;
};

inline const char* decodedAudioCodecName(DecodedAudioCodec codec) {
  switch (codec) {
    case DecodedAudioCodec::Wav: return "WAV";
    case DecodedAudioCodec::Mp3: return "MP3";
    case DecodedAudioCodec::Aac: return "AAC";
    case DecodedAudioCodec::M4a: return "M4A";
    case DecodedAudioCodec::Flac: return "FLAC";
    case DecodedAudioCodec::None: return "";
  }
  return "";
}

#endif
