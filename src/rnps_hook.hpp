#pragma once

namespace pfe::rnps {

// Attempts to install the RNPS bundle decrypt hooks in the current process.
// Returns true once at least one hook target is installed.
bool install();

// True after the Settings bundle patch hook is installed.
bool is_installed();

} // namespace pfe::rnps
