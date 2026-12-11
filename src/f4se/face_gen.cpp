#include "common/IPrefix.h"

#include "f4se/face_gen.h"

#include "f4se/GameForms.h"
#include "f4se/GameHandle.h"
#include "f4se/GameReferences.h"
#include "f4se/GameTypes.h"
#include "f4se/NiObjects.h"

#include <cmath>
#include <cstring>

#include "core/common.h"
#include "core/fo4og.h"
#include "f4se/game_bridge.h"
#include "f4se/runtime_image.h"

namespace ah::f4se {

using namespace fo4og;

struct FaceGenMorphs::Held {
    NiPointer<NiRefObject> ref;  // mantém a instância viva enquanto houver pesos nossos
    int count = 0;
};

namespace {

// Valida a instância pelo vtable observado; não confia só no RTTI.
bool IsFaceGen(const void* p) {
    if (!p) return false;
    return ReadField<uintptr_t>(p, 0) == Image().At(kFaceGenVtableRva);
}

float* Weights(void* face) { return reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(face) + kFaceGenWeights); }
SimpleLock* Lock(void* face) { return reinterpret_cast<SimpleLock*>(reinterpret_cast<uint8_t*>(face) + kFaceGenLock); }

// Actor+0x300 -> processo; processo+0x08 -> middle-high; middle-high+0x3C8 -> FaceGen.
void* FaceGenOf(Actor* actor) {
    void* process = ReadField<void*>(actor, kActorMiddleProcess);
    if (!process) return nullptr;
    void* middleHigh = ReadField<void*>(process, kProcessMiddleHigh);
    if (!middleHigh) return nullptr;
    void* face = ReadField<void*>(middleHigh, kMiddleHighFaceGen);
    return IsFaceGen(face) ? face : nullptr;
}

}  // namespace

bool FaceGenMorphs::Available() const { return Caps().face.ok; }

std::string FaceGenMorphs::UnavailableReason() const {
    return Caps().face.ok ? std::string() : "FaceGen desativado: " + Caps().face.reason;
}

uint64_t FaceGenMorphs::Resolve(uint32_t actorHandle) {
    if (!Available() || !actorHandle) return 0;
    NiPointer<TESObjectREFR> ref;
    UInt32 h = actorHandle;
    if (!LookupREFRByHandle(h, ref) || !ref) return 0;
    TESObjectREFR* r = ref;
    // ator válido, habilitado, com 3D e root node
    if (r->formType != kFormType_ACHR) return 0;
    if (r->flags & (TESForm::kFlag_IsDeleted | TESForm::kFlag_IsDisabled)) return 0;
    if (!r->GetObjectRootNode()) return 0;
    void* face = FaceGenOf(static_cast<Actor*>(r));
    return reinterpret_cast<uint64_t>(face);  // identidade; não é guardada como ponteiro cru
}

bool FaceGenMorphs::VanillaOwnsFace(uint32_t actorHandle) {
    NiPointer<TESObjectREFR> ref;
    UInt32 h = actorHandle;
    if (!LookupREFRByHandle(h, ref) || !ref) return false;
    TESObjectREFR* r = ref;
    if (r->formType != kFormType_ACHR) return false;
    return ActorInVanillaDialogue(static_cast<Actor*>(r));
}

bool FaceGenMorphs::Retain(uint64_t instance) {
    auto it = held_.find(instance);
    if (it != held_.end()) {
        ++it->second->count;
        return true;
    }
    void* face = reinterpret_cast<void*>(instance);
    if (!IsFaceGen(face)) return false;  // ainda no mesmo quadro do Resolve
    auto* held = new Held();
    held->ref = reinterpret_cast<NiRefObject*>(face);  // IncRef
    held->count = 1;
    held_[instance] = held;
    return true;
}

void FaceGenMorphs::Release(uint64_t instance) {
    auto it = held_.find(instance);
    if (it == held_.end()) return;
    if (--it->second->count <= 0) {
        delete it->second;  // DecRef
        held_.erase(it);
    }
}

bool FaceGenMorphs::Read(uint64_t instance, FaceWeights& current, uint32_t& poseSet) {
    if (!held_.count(instance)) return false;
    void* face = reinterpret_cast<void*>(instance);
    if (!IsFaceGen(face)) return false;
    SimpleLocker lock(Lock(face));
    std::memcpy(current.data(), Weights(face), sizeof(float) * kFaceMorphCount);
    poseSet = ReadField<uint32_t>(face, kFaceGenPoseSet);
    return true;
}

bool FaceGenMorphs::Write(uint64_t instance, const MorphMask& mask, const FaceWeights& values) {
    if (!held_.count(instance)) return false;
    void* face = reinterpret_cast<void*>(instance);
    if (!IsFaceGen(face)) return false;
    SimpleLocker lock(Lock(face));
    float* w = Weights(face);
    for (int m = 0; m < kFaceMorphCount; ++m) {
        if (!mask[m]) continue;
        float v = values[m];
        if (!std::isfinite(v)) continue;
        w[m] = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }
    return true;
}

LipConversionTables LoadLipTablesFromImage() {
    LipConversionTables t;
    auto load = [](uint32_t rva, size_t count, std::vector<float>& out, const char* what) {
        out.assign(count, 0.0f);
        if (!Image().Read(rva, out.data(), count * sizeof(float))) {
            AH_WARN("lip: tabela de %s fora da imagem", what);
            return false;
        }
        size_t finite = 0, nonzero = 0;
        for (float f : out) {
            if (std::isfinite(f)) {
                ++finite;
                if (f != 0.0f) ++nonzero;
            }
        }
        AH_INFO("lip: tabela de %s em 0x%X: %zu floats, %zu finitos, %zu não nulos", what, rva, count, finite, nonzero);
        return nonzero > 0;  // entradas não finitas são ignoradas na conversão
    };
    if (Caps().lipSpeech.ok) {
        t.speechValid = load(kSpeechTableRva, LipConversionTables::kSpeechFloats, t.speech, "fala");
    }
    if (t.speechValid && Caps().lipModifiers.ok) {
        t.modifiersValid = load(kModifierTableRva, LipConversionTables::kModifierFloats, t.modifiers, "modificadores");
    }
    return t;
}

}  // namespace ah::f4se
