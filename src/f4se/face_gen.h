// Camada editável de 54 pesos do FaceGen (FO4 OG 1.10.163), habilitada só se as
// assinaturas da capacidade FaceBase conferirem.
#pragma once

#include <map>
#include <mutex>

#include "core/interfaces.h"
#include "core/lip.h"

namespace ah::f4se {

class FaceGenMorphs final : public IFaceMorphs {
public:
    bool Available() const override;
    std::string UnavailableReason() const override;
    uint64_t Resolve(uint32_t actorHandle) override;
    bool VanillaOwnsFace(uint32_t actorHandle) override;
    bool Retain(uint64_t instance) override;
    void Release(uint64_t instance) override;
    bool Read(uint64_t instance, FaceWeights& current, uint32_t& poseSet) override;
    bool Write(uint64_t instance, const MorphMask& mask, const FaceWeights& values) override;

private:
    struct Held;
    std::map<uint64_t, Held*> held_;  // referência intrusiva por instância retida
};

// Copia e confere as tabelas de conversão LIP v1 da imagem do jogo.
LipConversionTables LoadLipTablesFromImage();

}  // namespace ah::f4se
