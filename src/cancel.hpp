#pragma once

#include <atomic>

namespace fb {

// Set by the console control handler. Benchmark loops check it between phases
// and between I/O submissions. A second Ctrl+C exits the process.
inline std::atomic<bool> gCancel{false};

}  // namespace fb
