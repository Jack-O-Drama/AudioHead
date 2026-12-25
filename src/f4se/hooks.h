// Ganchos opcionais (Hello e headtracking). Cada um só é instalado se as
// assinaturas conferirem; senão fica desativado com o motivo no log.
#pragma once

#include <atomic>
#include <mutex>
#include <set>
#include <string>

#include "core/head_rig.h"
#include "core/interfaces.h"

namespace ah {
class Engine;
}

namespace ah::f4se {

// ShowSubtitle (RVA 0x012B2F70): observa falante, INFO e sinal dirigido e
// encaminha ao motor. Preserva a chamada vanilla com todos os argumentos.
bool InstallHelloHook(std::string& reason);
bool HelloHookInstalled();

// Olhar do jogador (AudioHead), aplicado depois do update vanilla do
// PlayerCharacter (slot 0xCF da vtable em 0x02D438E8). Distribui yaw/pitch por
// SPINE2, Chest, Neck e HEAD com molas amortecidas (core/head_rig).
class PlayerHeadYaw final : public IHeadTracker {
public:
    static PlayerHeadYaw& Get();
    bool Install(std::string& reason);

    bool Available() const override { return installed_.load(); }
    std::string UnavailableReason() const override;
    void SetParams(const HeadTrackingParams& p) override;
    void SetTarget(uint32_t targetHandle) override { target_.store(targetHandle); }
    void Reset() override;
    void OnMenu(const std::string& menu, bool opening) override;

    // Chamado pelo gancho na thread do jogo.
    void BeforeVanillaUpdate();
    void AfterVanillaUpdate(void* player, float dt);

private:
    std::atomic<bool> installed_{false};
    std::atomic<uint32_t> target_{0};
    std::string reason_ = "não instalado";
    std::mutex m_;
    HeadTrackingParams params_;
    HeadAimSolver solver_;
    CameraAimState camState_;
    bool resetRequested_ = false;
    // Convenção das matrizes, descoberta no jogo no primeiro giro relevante.
    MatrixConvention convention_ = MatrixConvention::Unknown;
    int calibrationStage_ = 0;  // 0: tenta linhas; 1: tenta colunas
    bool disabled_ = false;     // nenhuma convenção conferiu: desliga com aviso
    bool missingLogged_ = false;
    int contested_ = 0;
    std::set<std::string> pausingMenus_;  // menus de pause_menus abertos agora (minúsculas)
    // Pose aplicada no quadro anterior, por osso (retido por referência intrusiva).
    struct Applied {
        void* node = nullptr;
        float saved[3][4] = {};
        float written[3][4] = {};
    };
    std::array<Applied, kHeadBoneCount> applied_{};
    void ReleaseAllLocked();
    void RestoreNowLocked();
};

}  // namespace ah::f4se
