#pragma once
// A broken file or a wrong link makes Gamebryo crash instead of failing: what may do so runs in here.
#include <functional>
#include <string>

// False when pfnWork crashed; kError then says in which functions.
bool Guard(const std::function<void()>& pfnWork, std::string& kError);
