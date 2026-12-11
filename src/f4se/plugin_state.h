#pragma once

#include "core/engine.h"

class VirtualMachine;

namespace ah::f4se {

Engine* GetEngine();  // nulo antes do F4SEPlugin_Load terminar
bool RegisterPapyrus(VirtualMachine* vm);

// Nomes registrados (para conferência com AudioHead.psc nos testes/log).
const char* const* RegisteredNativeNames(size_t& count);

}  // namespace ah::f4se
