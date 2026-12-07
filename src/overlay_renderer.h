#pragma once
#include <windows.h>
#include "light_math.h"

namespace screenlight {
bool Begin(HINSTANCE instance, HWND owner, UINT rebuildMessage, const light::Settings& settings);
void Update(const light::Settings& settings);
void Stop();
void Tick();
bool Exists();
void Shutdown();
}
