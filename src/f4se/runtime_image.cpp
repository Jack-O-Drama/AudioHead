#include "common/IPrefix.h"

#include "f4se/runtime_image.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "core/common.h"
#include "core/sha256.h"

namespace ah::f4se {

namespace {
RuntimeImage g_image;
Capabilities g_caps;
}  // namespace

bool RuntimeImage::Read(uint32_t rva, void* dst, size_t n) const {
    if (!base || static_cast<size_t>(rva) + n > size) return false;
    std::memcpy(dst, reinterpret_cast<const void*>(base + rva), n);
    return true;
}

fo4og::ImageReader RuntimeImage::Reader() const {
    return [this](uint32_t rva, void* dst, size_t n) { return Read(rva, dst, n); };
}

const RuntimeImage& Image() { return g_image; }
const Capabilities& Caps() { return g_caps; }

bool InitImage() {
    HMODULE exe = GetModuleHandleW(nullptr);
    if (!exe) return false;
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(exe);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(reinterpret_cast<const uint8_t*>(exe) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    g_image.base = reinterpret_cast<uintptr_t>(exe);
    g_image.size = nt->OptionalHeader.SizeOfImage;
    return true;
}

void VerifyAllCapabilities() {
    using fo4og::Capability;
    const auto read = g_image.Reader();
    auto one = [&](Capability c) {
        auto r = fo4og::Verify(c, read);
        if (r.ok) AH_INFO("runtime: %s — assinaturas conferem", fo4og::CapabilityName(c));
        else AH_WARN("runtime: %s DESATIVADO — %s", fo4og::CapabilityName(c), r.reason.c_str());
        return r;
    };
    g_caps.face = one(Capability::FaceBase);
    g_caps.lipSpeech = one(Capability::LipV1Speech);
    g_caps.lipModifiers = one(Capability::LipV1Modifiers);
    g_caps.tom3 = one(Capability::Tom3);
    g_caps.hello = one(Capability::Hello);
    g_caps.head = one(Capability::HeadTracking);
    // FaceGen é pré-requisito das conversões.
    if (!g_caps.face.ok) {
        for (auto* c : {&g_caps.lipSpeech, &g_caps.lipModifiers, &g_caps.tom3}) {
            if (c->ok) *c = {false, "depende da camada FaceGen, que está desativada"};
        }
    }
    if (!g_caps.lipSpeech.ok && g_caps.lipModifiers.ok) g_caps.lipModifiers = {false, "depende da conversão de fala"};
}

void LogImageHash() {
    wchar_t path[MAX_PATH * 2] = {};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return;
    FILE* f = _wfopen(path, L"rb");
    if (!f) {
        AH_WARN("runtime: não foi possível abrir o executável para conferir o SHA-256");
        return;
    }
    Sha256 h;
    std::vector<uint8_t> buf(1 << 20);
    size_t got;
    while ((got = std::fread(buf.data(), 1, buf.size(), f)) > 0) h.Update(buf.data(), got);
    std::fclose(f);
    const std::string hex = h.FinalHex();
    if (hex == fo4og::kImageSha256) AH_INFO("runtime: SHA-256 do executável = imagem observada");
    else AH_WARN("runtime: SHA-256 do executável difere da imagem observada (%s); valem as assinaturas de bytes", hex.c_str());
}

}  // namespace ah::f4se
