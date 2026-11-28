#pragma once

#include <windows.h>

namespace uk {

// Starts the agent thread inside the running UniKey (see agent.cpp).
void startAgent(HINSTANCE dll);

}  // namespace uk
