// Which fields of a recording are static and nothing else: half a second or more with no signal that shows anything. They
// are given out as they came: there is nothing in them to repair, and nothing for their neighbours to take.
#pragma once
#include <atomic>
#include <vector>

#include "notes_file.h"

namespace kp {

// One a field (none where the notes are damaged). Reads all of them: ends, with nothing, when stop is set.
std::vector<bool> lost_fields(const NotesReader &, const std::atomic<bool> *stop = nullptr);

}  // namespace kp
