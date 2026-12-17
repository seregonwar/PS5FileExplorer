#pragma once

namespace pfe {

extern const char* const kLegacyAssemblyPath;
extern const char* const kMscorlibAssemblyPath;
extern const char* const kLegacyAssemblyName;

extern const char* const kSettingsPluginPrefix;

// DebugSettings root manifest resource (intercepted to serve our File Explorer
// root when the top-level RN Settings entry opens DebugSettingsScreen).
extern const char* const kDebugSettingsXmlResource;

// Stock Debug Settings menu page exposed from our explorer root.
extern const char* const kStockDebugSettingsResource;

// Custom File Explorer pages served under the DebugSettings plugin.
extern const char* const kExplorerDataPrefix;
extern const char* const kExplorerRootResource;
extern const char* const kExplorerNodeResourcePrefix;
extern const char* const kExplorerFileResourcePrefix;

} // namespace pfe
