// Which fields of a recording are static and nothing else: half a second or more with no signal that shows anything. They
// are given out as they came: there is nothing in them to repair, and nothing for their neighbours to take.
#pragma once
#include <atomic>
#include <vector>

#include "notes_file.h"

namespace kp {

// One for each of up to `count` fields from `first` on (none where the notes are damaged), the same whatever is asked for
// at once. Reads their notes and a little either side: ends, with nothing, when stop is set.
std::vector<bool> lost_fields(const NotesReader &, size_t first = 0, size_t count = SIZE_MAX, const std::atomic<bool> *stop = nullptr);

}  // namespace kp
