#pragma once

namespace fps::core {

struct ApplicationOptions;

// Owns the single SDL window on the calling main thread. Returns on close/quit or frame limit.
// No graphics or scene yet. Local RAII services unwind on failure and allow repeated runs.
void runApplication(const ApplicationOptions &options);

} // namespace fps::core
