#include "radio/stream_title.h"

namespace voxone::radio {

namespace {

std::string trim(const std::string& s) {
  size_t b = 0;
  size_t e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
  return s.substr(b, e - b);
}

}  // namespace

StreamTitle splitStreamTitle(const std::string& icy) {
  StreamTitle t;
  const size_t sep = icy.find(" - ");
  if (sep == std::string::npos) {
    t.title = trim(icy);
    return t;
  }
  t.artist = trim(icy.substr(0, sep));
  t.title = trim(icy.substr(sep + 3));
  if (t.title.empty()) {  // "Artist - " : keep the visible text as the title
    t.title = t.artist;
    t.artist.clear();
  }
  return t;
}

}  // namespace voxone::radio
