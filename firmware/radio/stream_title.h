// ICY StreamTitle split for the displays (VOX-GEN2-20): "Artist - Title" -> artist, title on the
// first " - ". Without the separator the whole text is the title. Whitespace around the parts is
// trimmed; an empty part stays empty (no invented text).
#pragma once

#include <string>

namespace voxone::radio {

struct StreamTitle {
  std::string artist;
  std::string title;
};

StreamTitle splitStreamTitle(const std::string& icy);

}  // namespace voxone::radio
