// Imagem carregada do Fallout4.exe: base, faixa e capacidades verificadas por bytes.
#pragma once

#include <cstdint>
#include <string>

#include "core/fo4og.h"

namespace ah::f4se {

struct RuntimeImage {
    uintptr_t base = 0;
    size_t size = 0;
    bool InImage(uintptr_t p) const { return p >= base && p < base + size; }
    uintptr_t At(uint32_t rva) const { return base + rva; }
    bool Read(uint32_t rva, void* dst, size_t n) const;
    fo4og::ImageReader Reader() const;
};

const RuntimeImage& Image();
bool InitImage();  // chamada no F4SEPlugin_Load

// Resultado da verificação de cada capacidade (feita uma vez no carregamento).
struct Capabilities {
    fo4og::CapabilityCheck face, lipSpeech, lipModifiers, tom3, hello, head;
};
const Capabilities& Caps();
void VerifyAllCapabilities();  // registra no log cada resultado

// Lê um ponteiro no endereço dado (sem checagem de legibilidade além de não-nulo).
template <class T = uintptr_t>
inline T ReadField(const void* obj, uint32_t offset) {
    return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(obj) + offset);
}

// SHA-256 do Fallout4.exe em disco, comparado com a imagem observada (só log).
void LogImageHash();

}  // namespace ah::f4se
