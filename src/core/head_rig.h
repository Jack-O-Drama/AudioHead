// Olhar do jogador (AudioHead): matemática portátil e testável.
//
// O olhar é distribuído pela cadeia SPINE2 → Chest → Neck → Head, como uma
// pessoa que vira o tronco para olhar por cima do ombro. Cada osso tem a sua
// parcela do yaw/pitch e a sua própria mola (a cabeça chega primeiro, o tronco
// acompanha). As rotações são feitas em eixos do MUNDO (Z para o yaw, o eixo
// horizontal à direita do olhar para o pitch), convertidas para o espaço local
// de cada osso — assim não dependem dos eixos locais de cada bone.
#pragma once

#include <array>

#include "core/interfaces.h"

namespace ah {

struct Mat3 {
    float m[3][3];
    static Mat3 Identity();
};
Mat3 Mul(const Mat3& a, const Mat3& b);
Mat3 Transpose(const Mat3& a);

// Matriz que roda VETORES-LINHA (v' = v * M) em torno do eixo unitário (ax, ay, az)
// por 'angle' rad, sentido anti-horário pela regra da mão direita.
Mat3 RowRotation(float ax, float ay, float az, float angle);

// Convenção de matrizes do motor:
//  - Rows:    W = L * P  (as linhas de W são os eixos do osso no mundo)
//  - Columns: W = P * L  (as colunas de W são os eixos do osso no mundo)
// O plugin descobre qual vale no jogo verificando a rotação resultante.
enum class MatrixConvention { Unknown, Rows, Columns };

// Novo local para que o osso gire 'q' (rotação de vetores-linha, no mundo) em
// torno do próprio pivô, mantendo o pai como está.
Mat3 LocalForWorldRotation(MatrixConvention c, const Mat3& local, const Mat3& parentWorld, const Mat3& q);

// Confere se o mundo 'after' é 'before' rodado por 'q' na convenção dada.
bool WorldRotatedBy(MatrixConvention c, const Mat3& before, const Mat3& after, const Mat3& q, float tol = 0.02f);

// Eixos do mundo do osso (frente = +Y local) conforme a convenção.
void ForwardOf(MatrixConvention c, const Mat3& world, float& fx, float& fy, float& fz);

// ------------------------------------------------------------------ mola
// Suavização criticamente amortecida (sem tranco nem ultrapassagem), com
// velocidade máxima. 'velocity' é estado do chamador.
float SmoothDamp(float current, float target, float& velocity, float smoothTime, float maxSpeed, float dt);

// ------------------------------------------------------------------ mira
struct AimResult {
    bool active = false;
    float yaw = 0;    // rad, anti-horário positivo (alvo à esquerda > 0)
    float pitch = 0;  // rad, para cima positivo
};

// Olhar para um ponto (alvo explícito ou falante).
AimResult AimAtPoint(float fwdX, float fwdY, float headX, float headY, float headZ, float px, float py, float pz,
                     const HeadTrackingParams& p);

struct CameraAimInput {
    float fwdX = 0, fwdY = 1;               // frente do personagem (horizontal)
    float headX = 0, headY = 0, headZ = 0;  // cabeça no mundo
    float camX = 0, camY = 0, camZ = 0;     // câmera no mundo
    float camFwdX = 0, camFwdY = 1, camFwdZ = 0;  // direção da câmera
};

struct CameraAimState {
    bool eyeContact = false;  // olhando PARA a câmera (câmera à frente)
    bool active = false;
};

// Câmera à frente do rosto (até eye_contact_angle): olha PARA a câmera. Senão,
// olha para onde a câmera aponta, inclusive por cima do ombro, até
// camera_max_angle; além disso volta ao neutro. Histerese nas duas fronteiras.
AimResult AimFromCamera(const CameraAimInput& in, CameraAimState& st, const HeadTrackingParams& p);

// ------------------------------------------------------------------ distribuição
enum HeadBone { kBoneSpine = 0, kBoneChest = 1, kBoneNeck = 2, kBoneHead = 3, kHeadBoneCount = 4 };
const char* HeadBoneName(int bone);  // "SPINE2", "Chest", "Neck", "Head"

class HeadAimSolver {
public:
    // available: quais ossos existem neste esqueleto (as parcelas são renormalizadas).
    void Update(const AimResult& aim, const std::array<bool, kHeadBoneCount>& available, float dt,
                const HeadTrackingParams& p);
    void Snap();  // zera tudo na hora (1ª pessoa, recarga)
    float Yaw(int bone) const { return yaw_[bone]; }
    float Pitch(int bone) const { return pitch_[bone]; }
    float TotalYaw() const;
    float TotalPitch() const;
    bool Neutral() const;

private:
    std::array<float, kHeadBoneCount> yaw_{}, pitch_{}, yawVel_{}, pitchVel_{};
    float heldYaw_ = 0.0f, heldPitch_ = 0.0f;
};

// Parcelas normalizadas de yaw e pitch por osso.
void HeadShares(const HeadTrackingParams& p, const std::array<bool, kHeadBoneCount>& available,
                std::array<float, kHeadBoneCount>& yawShare, std::array<float, kHeadBoneCount>& pitchShare);

}  // namespace ah
