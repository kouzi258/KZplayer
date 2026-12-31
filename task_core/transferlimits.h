#pragma once

#include <atomic>

// The cache worker runs on its own thread. Playback never uses this budget.
namespace TransferLimits
{
inline std::atomic<int> downloadKiB{0};
inline std::atomic<int> downloadSlots{1};
inline std::atomic<int> uploadKiB{0};
}
