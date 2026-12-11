#pragma once

#include <string>

namespace ah::f4se {

// Abre Documents\My Games\Fallout4\F4SE\AudioHead.log (UTF-8) e liga o log do núcleo.
void OpenLog();
void LogRaw(const std::string& line);

}  // namespace ah::f4se
