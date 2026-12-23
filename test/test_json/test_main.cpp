// Host test: JSON writer escaping and structure (char signedness matters for bytes >= 0x80).
#include <unity.h>

#include <string>

#include "api/json_writer.h"

using voxone::api::JsonWriter;

void setUp() {}
void tearDown() {}

void test_structure() {
  JsonWriter w;
  w.beginObject().field("a", "x").field("b", true).field("n", int64_t{-5}).key("arr").beginArray();
  w.value("1").null().beginObject().endObject().endArray().field("u", uint32_t{4000000000u});
  w.field("z", static_cast<const char*>(nullptr)).endObject();
  TEST_ASSERT_EQUAL_STRING("{\"a\":\"x\",\"b\":true,\"n\":-5,\"arr\":[\"1\",null,{}],\"u\":4000000000,\"z\":null}",
                           w.str().c_str());
}

void test_escaping() {
  JsonWriter w;
  w.value("q\"b\\n\n\r\t\x01\x1f\x7f/");
  TEST_ASSERT_EQUAL_STRING("\"q\\\"b\\\\n\\n\\r\\t\\u0001\\u001f\\u007f/\"", w.str().c_str());
}

void test_utf8_passes_through() {
  JsonWriter w;
  w.value("Wyświetlacz ×");  // bytes >= 0x80 must not be escaped as control characters
  TEST_ASSERT_EQUAL_STRING("\"Wyświetlacz ×\"", w.str().c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_structure);
  RUN_TEST(test_escaping);
  RUN_TEST(test_utf8_passes_through);
  return UNITY_END();
}
