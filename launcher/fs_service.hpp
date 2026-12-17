#pragma once

namespace pfe {

/**
 * Runs the privileged filesystem service in the payload process.
 * Writes the IPC token, binds 127.0.0.1:29471 and serves requests forever.
 * Returns false only if initialization failed.
 */
bool start_fs_service();

} // namespace pfe
