#ifndef VOXONE_MEDIA_PLAY_MODE_H
#define VOXONE_MEDIA_PLAY_MODE_H

#include "folder_sequence.h"
#include "source_catalog.h"

namespace voxone {
namespace media_play_mode {

bool read(SourceId source, folder_sequence::Mode& mode);
bool write(SourceId source, folder_sequence::Mode mode);

}  // namespace media_play_mode
}  // namespace voxone

#endif

