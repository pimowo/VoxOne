#ifndef VOXONE_FOLDER_PLAYBACK_RUNTIME_H
#define VOXONE_FOLDER_PLAYBACK_RUNTIME_H

#include <cstddef>
#include <cstdint>

#include "folder_sequence.h"
#include "source_catalog.h"
#include "source_media_state.h"

namespace voxone {
namespace folder_playback {

enum class Command : uint8_t { Play, Next, Previous };

// Source adapters page a full catalogue; the shared CORE retains identities
// and history while URLs and titles are fetched for the selected item.
bool selectDlna(uint32_t browseJob, size_t itemIndex, const char* parent);
bool selectSd(const char* folder, const char* filePath);
bool command(SourceId source, Command input);
void stop(SourceId source);
void resetSessionForWake();
void sourceChanged(SourceId previous);
void sourceEntered(SourceId source);
void opened(SourceId source, uint32_t requestId, uint32_t token, bool success);
bool requestCurrent(SourceId source, uint32_t requestId);
void pcmStarted(uint32_t token);
void pauseConfirmed(uint32_t token);
void resumeConfirmed(uint32_t token);
void ended(uint32_t token, SourceMediaState::EndReason reason);
void service();
bool playing(SourceId source, const char* identity);
bool setMode(SourceId source, folder_sequence::Mode mode);
folder_sequence::Mode mode(SourceId source);
const char* errorMessage(SourceId source);
bool selectedFile(SourceId source, char* output, size_t capacity);

}  // namespace folder_playback
}  // namespace voxone

#endif
