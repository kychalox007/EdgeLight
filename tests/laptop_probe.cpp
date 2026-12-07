// Run only in a test environment: this probe can temporarily raise laptop brightness.
#include "../src/laptop_brightness.h"
#include <cstdio>
#include <string>

int main() {
    std::wstring error;
    bool enabled=laptop::EnableBoost(error);
    std::printf("Brightness boost: %s\n",enabled?"supported":"unsupported in this environment");
    if(!enabled) std::wprintf(L"Driver feedback: %ls\n",error.c_str());
    bool restored=laptop::Restore(error);
    std::printf("Restore / no pending change: %s\n",restored?"PASS":"FAIL");
    if(!restored) std::wprintf(L"Restore feedback: %ls\n",error.c_str());
    bool pending=laptop::IsBoosted();
    laptop::Shutdown();
    return restored && !pending?0:1;
}
