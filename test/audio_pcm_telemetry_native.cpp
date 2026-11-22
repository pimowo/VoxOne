#include "../src/core/audio_pcm_telemetry.h"

#include <cassert>
#include <fstream>
#include <iterator>
#include <string>

static std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

int main() {
  assert(std::string(decodedAudioCodecName(DecodedAudioCodec::None)).empty());
  assert(std::string(decodedAudioCodecName(DecodedAudioCodec::Mp3)) == "MP3");
  assert(std::string(decodedAudioCodecName(DecodedAudioCodec::Aac)) == "AAC");
  assert(std::string(decodedAudioCodecName(DecodedAudioCodec::Flac)) == "FLAC");

  const std::string audio = readFile("src/audioI2S/Audio.cpp");
  const std::string header = readFile("src/audioI2S/AudioEx.h");
  assert(audio.find("const uint32_t pcmSamples = m_validSamples") !=
         std::string::npos);
  assert(audio.find("if(pcmFrameWritten)") != std::string::npos);
  assert(audio.find("m_pcmFramesWritten.fetch_add(1") != std::string::npos);
  assert(audio.find("m_pcmBytesWritten.fetch_add(pcmSamples * sizeof(uint32_t)") !=
         std::string::npos);
  assert(header.find("AudioPcmTelemetry pcmTelemetry() const") !=
         std::string::npos);
  assert(header.find("m_decodedBitRate") != std::string::npos);
  assert(header.find("m_pcmFramesWritten") != std::string::npos);
  assert(header.find("m_pcmBytesWritten") != std::string::npos);
  return 0;
}
