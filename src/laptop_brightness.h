#pragma once
#include <string>

// Call from the same UI thread. The module owns its COM initialization reference.
namespace laptop {
bool EnableBoost(std::wstring& error);
bool Restore(std::wstring& error);
bool IsBoosted();
// Final cleanup; calls after shutdown cannot start new WMI operations.
void Shutdown();
}
