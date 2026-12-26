// Which fields of a recording are static and nothing else: half a second or more with no signal that shows anything. They
// are given out as they came: there is nothing in them to repair, and nothing for their neighbours to take.
#pragma once
#include <vector>

#include "notes_file.h"

namespace kp {

std::vector<bool> lost_fields(const NotesReader &);  // one a field (none where the notes are damaged)

}  // namespace kp
