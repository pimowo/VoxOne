// Host test: config file format v1 (header, CRC, structure, corruption, truncation, overflow).
#include <unity.h>

#include <string>

#include "config/config_file.h"
#include "config/crc32.h"

using namespace voxone::config;

namespace {

Selection sample() {
  Selection s;
  s.slot(Slot::Display) = "st7796s_480x320";
  s.slot(Slot::AudioOut) = "audio_none";
  s.slot(Slot::Input) = "input_none";
  s.options = {"rtc_ds3231", "sd_card"};
  return s;
}

// Builds a file with a valid header/CRC around an arbitrary payload.
std::string withPayload(const std::string& payload, uint16_t version = kConfigVersion) {
  std::string f = "VXHW";
  f += static_cast<char>(version & 0xFF);
  f += static_cast<char>(version >> 8);
  f += static_cast<char>(16);
  f += '\0';
  const uint32_t len = static_cast<uint32_t>(payload.size());
  for (int i = 0; i < 4; ++i) f += static_cast<char>((len >> (8 * i)) & 0xFF);
  uint32_t crc = crc32(reinterpret_cast<const uint8_t*>(f.data()), 12);
  crc = crc32(reinterpret_cast<const uint8_t*>(payload.data()), payload.size(), crc);
  for (int i = 0; i < 4; ++i) f += static_cast<char>((crc >> (8 * i)) & 0xFF);
  return f + payload;
}

DecodeError decode(const std::string& f) {
  Selection s;
  return decodeConfig(f, s);
}

const char* kValidPayload = "display=a\naudio_out=b\ninput=c\npower=\noptions=\n";

}  // namespace

void setUp() {}
void tearDown() {}

void test_crc32_reference_vector() {
  const char* v = "123456789";
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32(reinterpret_cast<const uint8_t*>(v), 9));
  // Incremental == one shot.
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32(reinterpret_cast<const uint8_t*>(v + 4), 5,
                                             crc32(reinterpret_cast<const uint8_t*>(v), 4)));
}

void test_roundtrip_and_layout() {
  const std::string f = encodeConfig(sample());
  TEST_ASSERT_EQUAL_STRING_LEN("VXHW", f.data(), 4);
  TEST_ASSERT_EQUAL_UINT8(2, static_cast<uint8_t>(f[4]));  // format v2
  TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(f[5]));
  TEST_ASSERT_EQUAL_UINT8(16, static_cast<uint8_t>(f[6]));
  const std::string payload = f.substr(16);
  TEST_ASSERT_EQUAL_STRING(
      "display=st7796s_480x320\naudio_out=audio_none\ninput=input_none\npower=\noptions=rtc_ds3231,sd_card\n",
      payload.c_str());
  Selection back;
  TEST_ASSERT_TRUE(decodeConfig(f, back) == DecodeError::None);
  TEST_ASSERT_TRUE(back == sample());
  TEST_ASSERT_TRUE(f == encodeConfig(back));  // canonical
}

// v1 files (M2b..M3a) decode with version 1; v2 with version 2; the payload is identical.
void test_version_is_reported_and_v1_migrates_to_auto() {
  std::string f = encodeConfig(sample());
  Selection back;
  uint16_t version = 0;
  TEST_ASSERT_TRUE(decodeConfig(f, back, &version) == DecodeError::None);
  TEST_ASSERT_EQUAL(2, version);
  f[4] = 1;  // same payload as v1; the CRC covers the header, so recompute it
  const auto* p = reinterpret_cast<const uint8_t*>(f.data());
  const uint32_t crc = crc32(p + 16, f.size() - 16, crc32(p, 12));
  for (int i = 0; i < 4; ++i) f[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  version = 0;
  TEST_ASSERT_TRUE(decodeConfig(f, back, &version) == DecodeError::None);
  TEST_ASSERT_EQUAL(1, version);
  TEST_ASSERT_TRUE(back == sample());
  const Selection m = migrateFromV1(back);
  for (Slot slot : kSlots) TEST_ASSERT_EQUAL_STRING("", m.slot(slot).c_str());
  TEST_ASSERT_TRUE(m.options == sample().options);
  for (uint8_t bad : {0, 3, 255}) {
    std::string g = encodeConfig(sample());
    g[4] = static_cast<char>(bad);
    TEST_ASSERT_TRUE(decodeConfig(g, back) == DecodeError::UnsupportedVersion);
  }
}

void test_default_like_selection_with_empty_slots() {
  Selection s;  // all empty
  Selection back;
  TEST_ASSERT_TRUE(decodeConfig(encodeConfig(s), back) == DecodeError::None);
  TEST_ASSERT_TRUE(back == s);
}

void test_encode_refuses_unrepresentable_values() {
  Selection s = sample();
  s.slot(Slot::Display) = "Bad-Id";
  TEST_ASSERT_TRUE(encodeConfig(s).empty());
  s = sample();
  s.slot(Slot::Display) = std::string(41, 'a');
  TEST_ASSERT_TRUE(encodeConfig(s).empty());
  s = sample();
  s.options = {"sd_card", "rtc_ds3231"};  // not sorted
  TEST_ASSERT_TRUE(encodeConfig(s).empty());
}

void test_every_single_bit_flip_is_detected() {
  const std::string f = encodeConfig(sample());
  for (size_t i = 0; i < f.size(); ++i) {
    for (int bit = 0; bit < 8; ++bit) {
      std::string g = f;
      g[i] = static_cast<char>(g[i] ^ (1 << bit));
      TEST_ASSERT_FALSE(decode(g) == DecodeError::None);
    }
  }
}

void test_every_truncation_is_detected() {
  const std::string f = encodeConfig(sample());
  for (size_t n = 0; n < f.size(); ++n) {
    const DecodeError e = decode(f.substr(0, n));
    TEST_ASSERT_TRUE(n < 4 ? e == DecodeError::Truncated : e != DecodeError::None);
  }
  TEST_ASSERT_TRUE(decode(f.substr(0, 20)) == DecodeError::Truncated);
}

void test_header_errors() {
  std::string f = encodeConfig(sample());
  TEST_ASSERT_TRUE(decode(f + "x") == DecodeError::TrailingData);
  std::string m = f;
  m[0] = 'Y';
  TEST_ASSERT_TRUE(decode(m) == DecodeError::BadMagic);
  TEST_ASSERT_TRUE(decode(withPayload(kValidPayload, 3)) == DecodeError::UnsupportedVersion);
  TEST_ASSERT_TRUE(decode(withPayload(kValidPayload, 1)) == DecodeError::None);  // v1: migrated by the store
  TEST_ASSERT_TRUE(decode(withPayload(kValidPayload, 0)) == DecodeError::UnsupportedVersion);
  std::string h = withPayload(kValidPayload);
  h[6] = 20;
  TEST_ASSERT_TRUE(decode(h) == DecodeError::BadHeader);
  std::string c = f;
  c[12] = static_cast<char>(c[12] ^ 0xFF);
  TEST_ASSERT_TRUE(decode(c) == DecodeError::CrcMismatch);
}

void test_overflow_is_rejected_without_reading_past_the_buffer() {
  // Declared length far above the limit, file itself short.
  std::string f = withPayload(kValidPayload);
  f[8] = static_cast<char>(0xFF);
  f[9] = static_cast<char>(0xFF);
  f[10] = static_cast<char>(0xFF);
  f[11] = static_cast<char>(0x7F);
  TEST_ASSERT_TRUE(decode(f) == DecodeError::TooLarge);
  // Exactly kMaxPayload is accepted by the header check, kMaxPayload + 1 is not.
  TEST_ASSERT_TRUE(decode(withPayload(std::string(kMaxPayload, 'x'))) == DecodeError::BadStructure);
  TEST_ASSERT_TRUE(decode(withPayload(std::string(kMaxPayload + 1, 'x'))) == DecodeError::TooLarge);
}

void test_structure_errors() {
  TEST_ASSERT_TRUE(decode(withPayload(kValidPayload)) == DecodeError::None);
  const char* bad[] = {
      "display=a\naudio_out=b\ninput=c\npower=\n",                               // missing options
      "display=a\naudio_out=b\ninput=c\npower=\noptions=\noptions=\n",           // duplicate key
      "display=a\ndisplay=a\naudio_out=b\ninput=c\npower=\noptions=\n",          // duplicate slot
      "display=a\naudio_out=b\ninput=c\npower=\noptions=\ntheme=x\n",            // unknown key
      "display=a\naudio_out=b\ninput=c\npower=\noptions=",                       // no final newline
      "display=A\naudio_out=b\ninput=c\npower=\noptions=\n",                     // upper case
      "display=a b\naudio_out=b\ninput=c\npower=\noptions=\n",                   // space
      "display=a\naudio_out=b\ninput=c\npower=\noptions=x,x\n",                  // duplicate option
      "display=a\naudio_out=b\ninput=c\npower=\noptions=y,x\n",                  // unsorted
      "display=a\naudio_out=b\ninput=c\npower=\noptions=x,\n",                   // empty element
      "display\naudio_out=b\ninput=c\npower=\noptions=\n",                       // no '='
      "display=a\r\naudio_out=b\ninput=c\npower=\noptions=\n",                   // CR
      "display=\xc5\x82\naudio_out=b\ninput=c\npower=\noptions=\n",              // non-ASCII
      "display=a\0\naudio_out=b\ninput=c\npower=\noptions=\n",                   // NUL (truncates literal)
  };
  for (const char* p : bad) TEST_ASSERT_TRUE_MESSAGE(decode(withPayload(p)) == DecodeError::BadStructure, p);
  const std::string nul = std::string("display=a") + '\0' + "\naudio_out=b\ninput=c\npower=\noptions=\n";
  TEST_ASSERT_TRUE(decode(withPayload(nul)) == DecodeError::BadStructure);
  const std::string longId = "display=" + std::string(41, 'a') + "\naudio_out=b\ninput=c\npower=\noptions=\n";
  TEST_ASSERT_TRUE(decode(withPayload(longId)) == DecodeError::BadStructure);
}

void test_failed_decode_leaves_output_untouched() {
  Selection s = sample();
  TEST_ASSERT_TRUE(decodeConfig(withPayload("display=a\n"), s) == DecodeError::BadStructure);
  TEST_ASSERT_TRUE(s == sample());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_crc32_reference_vector);
  RUN_TEST(test_roundtrip_and_layout);
  RUN_TEST(test_version_is_reported_and_v1_migrates_to_auto);
  RUN_TEST(test_default_like_selection_with_empty_slots);
  RUN_TEST(test_encode_refuses_unrepresentable_values);
  RUN_TEST(test_every_single_bit_flip_is_detected);
  RUN_TEST(test_every_truncation_is_detected);
  RUN_TEST(test_header_errors);
  RUN_TEST(test_overflow_is_rejected_without_reading_past_the_buffer);
  RUN_TEST(test_structure_errors);
  RUN_TEST(test_failed_decode_leaves_output_untouched);
  return UNITY_END();
}
