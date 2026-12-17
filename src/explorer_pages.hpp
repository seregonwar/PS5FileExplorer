#pragma once

#include <string>

namespace pfe::pages {

/** Serves the generated File Explorer XML pages. */
bool route_resource(const std::string& resource_name, std::string* xml_out);

/** Handles presses on File Explorer action buttons. Returns true if consumed. */
bool handle_press(const std::string& element_id);

} // namespace pfe::pages
