#include "common/IPrefix.h"

#include "f4se/hooks.h"

#include "f4se/GameCamera.h"
#include "f4se/GameForms.h"
#include "f4se/GameHandle.h"
#include "f4se/GameMenus.h"
#include "f4se/GameReferences.h"
#include "f4se/NiNodes.h"
#include "f4se/NiObjects.h"
#include "f4se_common/BranchTrampoline.h"
#include "f4se_common/SafeWrite.h"
#define XBYAK_NO_OP_NAMES  // and_/or_ (evita conflito com /permissive- e clang)
#include "xbyak/xbyak.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/arbiters.h"
#include "core/common.h"
#include "core/engine.h"
#include "core/fo4og.h"
#include "f4se/game_bridge.h"
#include "f4se/plugin_state.h"
#include "f4se/runtime_image.h"

namespace ah::f4se {

using namespace fo4og;

namespace {
bool g_trampolinesReady = false;

bool EnsureTrampolines() {
    if (g_trampolinesReady) return true;
    // Pequenos: um desvio de 5 bytes e uma caverna de poucas instruções.
    if (!g_branchTrampoline.Create(256)) return false;
    if (!g_localTrampoline.Create(256)) return false;
    g_trampolinesReady = true;
    return true;
}
}  // namespace

// ================================================================== Hello
namespace {
using ShowSubtitleFn = uintptr_t (*)(void* manager, TESObjectREFR* speaker, void* text, TESForm* info, bool directed);
ShowSubtitleFn g_showSubtitleOriginal = nullptr;
std::atomic<bool> g_helloInstalled{false};

uintptr_t ShowSubtitle_Hook(void* manager, TESObjectREFR* speaker, void* text, TESForm* info, bool directed) {
    // Só observa; o ponteiro de texto não é lido nem retido.
    if (speaker) {
        if (Engine* e = GetEngine()) {
            const uint32_t handle = HandleFromActor(speaker->formType == kFormType_ACHR ? static_cast<Actor*>(speaker) : nullptr);
            const uint32_t infoId = (info && info->formType == kFormType_INFO) ? info->formID : 0;
            if (handle) e->OnSubtitleObserved(handle, infoId, directed);
        }
    }
    return g_showSubtitleOriginal(manager, speaker, text, info, directed);
}
}  // namespace

bool InstallHelloHook(std::string& reason) {
    if (!Caps().hello.ok) {
        reason = Caps().hello.reason;
        return false;
    }
    if (!EnsureTrampolines()) {
        reason = "falha ao criar trampolim";
        return false;
    }
    const uintptr_t target = Image().At(kShowSubtitleRva);

    // Caverna: executa a instrução relocada (mov [rsp+18h], rbx) e volta para target+5.
    struct Cave : Xbyak::CodeGenerator {
        Cave(void* buf, uintptr_t resume) : Xbyak::CodeGenerator(4096, buf) {
            Xbyak::Label back;
            mov(ptr[rsp + 0x18], rbx);
            jmp(ptr[rip + back]);
            L(back);
            dq(resume);
        }
    };
    void* buf = g_localTrampoline.StartAlloc();
    Cave cave(buf, target + kShowSubtitleRelocated);
    g_localTrampoline.EndAlloc(cave.getCurr());
    // Confere que a instrução relocada foi codificada exatamente como os bytes originais.
    if (std::memcmp(buf, reinterpret_cast<const void*>(target), kShowSubtitleRelocated) != 0) {
        reason = "codificação da instrução relocada não confere";
        return false;
    }
    g_showSubtitleOriginal = reinterpret_cast<ShowSubtitleFn>(buf);
    if (!g_branchTrampoline.Write5Branch(target, reinterpret_cast<uintptr_t>(ShowSubtitle_Hook))) {
        reason = "falha ao escrever o desvio";
        return false;
    }
    g_helloInstalled.store(true);
    return true;
}

bool HelloHookInstalled() { return g_helloInstalled.load(); }

// ================================================================== headtracking
namespace {
using PlayerUpdateFn = uintptr_t (*)(PlayerCharacter* self, float dt, uintptr_t a3, uintptr_t a4);
PlayerUpdateFn g_playerUpdateOriginal = nullptr;

uintptr_t PlayerUpdate_Hook(PlayerCharacter* self, float dt, uintptr_t a3, uintptr_t a4) {
    PlayerHeadYaw& h = PlayerHeadYaw::Get();
    h.BeforeVanillaUpdate();
    const uintptr_t r = g_playerUpdateOriginal(self, dt, a3, a4);
    h.AfterVanillaUpdate(self, dt);
    return r;
}

using UpdateNodeFn = void (*)(NiAVObject*, NiAVObject::NiUpdateData*);

bool CallNodeUpdate(NiAVObject* node) {
    const uintptr_t vtbl = ReadField(node, 0);
    if (!Image().InImage(vtbl)) return false;
    const auto fn = ReadField<UpdateNodeFn>(reinterpret_cast<void*>(vtbl), kNiAVObjectUpdateSlot * 8);
    if (!Image().InImage(reinterpret_cast<uintptr_t>(fn))) return false;
    NiAVObject::NiUpdateData ud;  // zerado
    fn(node, &ud);
    return true;
}

bool SameRot(const float a[3][4], const float b[3][4]) {
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            if (a[r][c] != b[r][c]) return false;
    return true;
}

NiAVObject* HeadOf(TESObjectREFR* ref) {
    NiNode* root = ref ? ref->GetObjectRootNode() : nullptr;  // esqueleto de 3ª pessoa
    if (!root) return nullptr;
    static BSFixedString head("HEAD");
    return root->GetObjectByName(&head);
}

bool ThirdPerson() {
    PlayerCamera* cam = *g_playerCamera;
    if (!cam) return false;
    const SInt32 id = cam->GetCameraStateId(cam->cameraState);
    return id == PlayerCamera::kCameraState_ThirdPerson1 || id == PlayerCamera::kCameraState_ThirdPerson2;
}

bool BlockedByUi() {
    UI* ui = *g_ui;
    if (!ui) return true;
    static BSFixedString dialogue("DialogueMenu");
    return ui->numPauseGame > 0 || ui->IsMenuOpen(dialogue);
}
}  // namespace

PlayerHeadYaw& PlayerHeadYaw::Get() {
    static PlayerHeadYaw instance;
    return instance;
}

std::string PlayerHeadYaw::UnavailableReason() const { return installed_.load() ? std::string() : reason_; }

void PlayerHeadYaw::SetParams(const HeadTrackingParams& p) {
    std::lock_guard<std::mutex> lock(m_);
    params_ = p;
}

bool PlayerHeadYaw::Install(std::string& reason) {
    if (!Caps().head.ok) {
        reason_ = reason = Caps().head.reason;
        return false;
    }
    const uintptr_t slot = Image().At(kPlayerVtableRva) + kPlayerUpdateSlot * 8;
    uintptr_t current = 0;
    if (!Image().Read(kPlayerVtableRva + kPlayerUpdateSlot * 8, &current, sizeof(current))) {
        reason_ = reason = "vtable do PlayerCharacter fora da imagem";
        return false;
    }
    if (current != Image().At(kPlayerUpdateRva)) {
        reason_ = reason = "slot 0xCF não aponta para o update observado (outro plugin já o alterou?)";
        return false;
    }
    g_playerUpdateOriginal = reinterpret_cast<PlayerUpdateFn>(current);
    SafeWrite64(slot, reinterpret_cast<UInt64>(&PlayerUpdate_Hook));
    installed_.store(true);
    reason_.clear();
    return true;
}

namespace {
Mat3 ToMat(const float d[3][4]) {
    Mat3 m{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) m.m[r][c] = d[r][c];
    return m;
}

void FromMat(const Mat3& m, float d[3][4]) {
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) d[r][c] = m.m[r][c];
}

bool FiniteMat(const Mat3& m) {
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            if (!std::isfinite(m.m[r][c])) return false;
    return true;
}

const char* ConventionName(MatrixConvention c) {
    return c == MatrixConvention::Columns ? "colunas" : "linhas";
}

// Ossos do olhar, do pai para o filho. Nomes do esqueleto humano do FO4
// (a busca do motor não diferencia maiúsculas).
void BonesOf(NiNode* root, NiAVObject* out[kHeadBoneCount]) {
    static BSFixedString names[kHeadBoneCount] = {BSFixedString("SPINE2"), BSFixedString("Chest"),
                                                  BSFixedString("Neck"), BSFixedString("HEAD")};
    for (int b = 0; b < kHeadBoneCount; ++b) {
        NiAVObject* n = root ? root->GetObjectByName(&names[b]) : nullptr;
        out[b] = (n && n->m_parent) ? n : nullptr;
    }
}
}  // namespace

void PlayerHeadYaw::ReleaseAllLocked() {
    for (auto& a : applied_) {
        if (a.node) static_cast<NiRefObject*>(static_cast<NiAVObject*>(a.node))->DecRef();
        a.node = nullptr;
    }
}

void PlayerHeadYaw::RestoreNowLocked() {
    // Desfaz a correção deste quadro (cabeça → coluna) e atualiza a partir do osso mais alto.
    NiAVObject* top = nullptr;
    for (int b = kHeadBoneCount - 1; b >= 0; --b) {
        auto& a = applied_[b];
        if (!a.node) continue;
        auto* node = static_cast<NiAVObject*>(a.node);
        std::memcpy(node->m_localTransform.rot.data, a.saved, sizeof(a.saved));
        top = node;
    }
    if (top) CallNodeUpdate(top);
    ReleaseAllLocked();
}

void PlayerHeadYaw::Reset() {
    std::lock_guard<std::mutex> lock(m_);
    target_.store(0);
    pausingMenus_.clear();
    resetRequested_ = true;  // aplicado no próximo update, na thread do jogo
}

void PlayerHeadYaw::OnMenu(const std::string& menu, bool opening) {
    std::lock_guard<std::mutex> lock(m_);
    if (opening && menu == "MainMenu") {
        pausingMenus_.clear();
        return;
    }
    if (!MenuPausesHead(params_, menu)) return;
    const std::string key = ToLowerAscii(menu);
    if (opening) {
        if (pausingMenus_.insert(key).second) AH_INFO("olhar: pausado enquanto %s estiver aberto", menu.c_str());
    } else if (pausingMenus_.erase(key) && pausingMenus_.empty()) {
        AH_INFO("olhar: retomado (%s fechado)", menu.c_str());
    }
}

void PlayerHeadYaw::BeforeVanillaUpdate() {
    std::lock_guard<std::mutex> lock(m_);
    // Restaura cada osso só se ele ainda tem a rotação que escrevemos. Se outro
    // escritor (animação, Smooth HeadTracking...) já mudou a pose, não mexe: a
    // correção do próximo quadro é composta sobre a pose que ele deixou.
    for (int b = kHeadBoneCount - 1; b >= 0; --b) {
        auto& a = applied_[b];
        if (!a.node) continue;
        auto* node = static_cast<NiAVObject*>(a.node);
        if (SameRot(node->m_localTransform.rot.data, a.written)) {
            std::memcpy(node->m_localTransform.rot.data, a.saved, sizeof(a.saved));
        } else if (++contested_ == 1) {
            AH_DEBUG("olhar: pose de %s alterada por outro escritor; sem restauração", HeadBoneName(b));
        }
    }
    ReleaseAllLocked();
}

void PlayerHeadYaw::AfterVanillaUpdate(void* playerPtr, float dt) {
    std::lock_guard<std::mutex> lock(m_);
    auto* player = static_cast<PlayerCharacter*>(playerPtr);
    if (!std::isfinite(dt) || dt <= 0.0f) dt = 1.0f / 60.0f;
    if (resetRequested_) {
        resetRequested_ = false;
        solver_.Snap();
        camState_ = CameraAimState{};
        contested_ = 0;
        return;
    }
    if (disabled_) return;
    // LooksMenu, ScreenArcherMenu... (pause_menus): cabeça reta e parada para editar
    // ou posar. Sem correção aplicada, o osso fica com a pose da animação.
    if (!pausingMenus_.empty()) {
        solver_.Snap();
        camState_ = CameraAimState{};
        return;
    }
    // Primeira pessoa: o esqueleto de 3ª pessoa não aparece; zera na hora.
    if (!player || !ThirdPerson()) {
        solver_.Snap();
        camState_ = CameraAimState{};
        return;
    }
    NiNode* root = player->GetObjectRootNode();
    NiAVObject* bones[kHeadBoneCount] = {};
    BonesOf(root, bones);
    NiAVObject* head = bones[kBoneHead];
    if (!root || !head) {
        solver_.Snap();
        return;
    }
    std::array<bool, kHeadBoneCount> available{};
    for (int b = 0; b < kHeadBoneCount; ++b) available[b] = bones[b] != nullptr;
    if (!missingLogged_ && !(available[kBoneSpine] && available[kBoneChest] && available[kBoneNeck])) {
        missingLogged_ = true;
        AH_WARN("olhar: esqueleto sem %s%s%s; parcelas redistribuídas entre os ossos presentes",
                available[kBoneSpine] ? "" : "SPINE2 ", available[kBoneChest] ? "" : "Chest ",
                available[kBoneNeck] ? "" : "Neck");
    }

    const MatrixConvention conv = convention_ != MatrixConvention::Unknown ? convention_
                                  : calibrationStage_ == 0              ? MatrixConvention::Rows
                                                                        : MatrixConvention::Columns;
    float fx, fy, fz;
    ForwardOf(conv, ToMat(root->m_worldTransform.rot.data), fx, fy, fz);
    const float fl = std::hypot(fx, fy);
    if (!(fl > 0.1f)) return;  // personagem deitado/de cabeça para baixo: não mexe
    fx /= fl;
    fy /= fl;

    HeadTrackingParams p = params_;
    const bool weapon = player->actorState.IsWeaponDrawn();
    const bool combat = player->IsInCombat();
    if (weapon) {
        // Girar coluna/peito desvia a mira e os braços: com arma, só pescoço e cabeça.
        available[kBoneSpine] = available[kBoneChest] = false;
        p.maxYaw = (std::min)(p.maxYaw, p.maxYawWeapon);
    }

    const NiPoint3 hp = head->m_worldTransform.pos;
    AimResult aim;
    bool cameraPath = false;
    if (!BlockedByUi()) {
        const uint32_t target = target_.load();
        if (target) {
            NiPointer<TESObjectREFR> ref;
            UInt32 h = target;
            if (LookupREFRByHandle(h, ref) && ref) {
                TESObjectREFR* t = ref;
                const float dx = t->pos.x - player->pos.x, dy = t->pos.y - player->pos.y, dz = t->pos.z - player->pos.z;
                if (t->parentCell == player->parentCell && std::sqrt(dx * dx + dy * dy + dz * dz) <= p.maxDistance) {
                    NiAVObject* targetHead = HeadOf(t);
                    // Sem cabeça (criatura/objeto): mira um pouco acima da origem.
                    const NiPoint3 tp = targetHead ? targetHead->m_worldTransform.pos
                                                   : NiPoint3(t->pos.x, t->pos.y, t->pos.z + 100.0f);
                    aim = AimAtPoint(fx, fy, hp.x, hp.y, hp.z, tp.x, tp.y, tp.z, p);
                }
            }
        }
        if (!aim.active && p.followCamera && (!weapon || p.followWithWeaponDrawn) && (!combat || p.followInCombat)) {
            const auto* camera = *g_playerCamera;
            if (camera && camera->cameraNode) {
                const auto& ct = camera->cameraNode->m_worldTransform;
                CameraAimInput in;
                in.fwdX = fx;
                in.fwdY = fy;
                in.headX = hp.x;
                in.headY = hp.y;
                in.headZ = hp.z;
                in.camX = ct.pos.x;
                in.camY = ct.pos.y;
                in.camZ = ct.pos.z;
                // Frente da câmera: eixo Y da base (linha 1), como observado no jogo.
                in.camFwdX = ct.rot.data[1][0];
                in.camFwdY = ct.rot.data[1][1];
                in.camFwdZ = ct.rot.data[1][2];
                aim = AimFromCamera(in, camState_, p);
                cameraPath = true;
            }
        }
    }
    if (!cameraPath) camState_ = CameraAimState{};

    solver_.Update(aim, available, dt, p);
    if (solver_.Neutral()) return;  // neutro: nada a aplicar

    // Eixo do pitch: horizontal, à direita da direção para onde o olhar aponta.
    const float total = solver_.TotalYaw();
    const float c = std::cos(total), s = std::sin(total);
    const float dirX = fx * c - fy * s, dirY = fx * s + fy * c;
    const float rightX = dirY, rightY = -dirX;

    const Mat3 headBefore = ToMat(head->m_worldTransform.rot.data);
    Mat3 qTotal = Mat3::Identity();
    float appliedMagnitude = 0.0f;
    for (int b = 0; b < kHeadBoneCount; ++b) {
        NiAVObject* node = bones[b];
        if (!node) continue;
        const float yaw = solver_.Yaw(b), pitch = solver_.Pitch(b);
        if (yaw == 0.0f && pitch == 0.0f) continue;
        const Mat3 q = Mul(RowRotation(0, 0, 1, yaw), RowRotation(rightX, rightY, 0, pitch));
        const Mat3 parent = ToMat(node->m_parent->m_worldTransform.rot.data);
        auto& a = applied_[b];
        auto& local = node->m_localTransform.rot.data;
        std::memcpy(a.saved, local, sizeof(a.saved));
        const Mat3 nl = LocalForWorldRotation(conv, ToMat(a.saved), parent, q);
        if (!FiniteMat(nl)) continue;
        FromMat(nl, local);
        std::memcpy(a.written, local, sizeof(a.written));
        static_cast<NiRefObject*>(node)->IncRef();
        a.node = node;
        if (!CallNodeUpdate(node)) {
            // Sem atualização validada: desfaz tudo para não deixar pose inconsistente.
            RestoreNowLocked();
            return;
        }
        qTotal = Mul(qTotal, q);
        appliedMagnitude += std::fabs(yaw) + std::fabs(pitch);
    }

    // Calibração: no primeiro giro relevante confere se a cabeça girou exatamente
    // o pedido no mundo. Confere → trava a convenção. Não confere → desfaz e tenta a
    // outra no quadro seguinte; nenhuma confere → desliga com aviso no log.
    if (convention_ == MatrixConvention::Unknown && appliedMagnitude > 0.05f) {
        const Mat3 headAfter = ToMat(head->m_worldTransform.rot.data);
        if (WorldRotatedBy(conv, headBefore, headAfter, qTotal, 0.03f)) {
            convention_ = conv;
            AH_INFO("olhar: convenção de matrizes calibrada no jogo (%s); %d ossos ativos", ConventionName(conv),
                    int(available[0]) + int(available[1]) + int(available[2]) + int(available[3]));
        } else {
            RestoreNowLocked();
            if (calibrationStage_ == 0) {
                calibrationStage_ = 1;
                AH_INFO("olhar: convenção por linhas não conferiu; testando colunas");
            } else {
                disabled_ = true;
                solver_.Snap();
                AH_WARN("olhar: nenhuma convenção de matrizes conferiu; olhar desativado nesta sessão");
            }
        }
    }
}

}  // namespace ah::f4se
