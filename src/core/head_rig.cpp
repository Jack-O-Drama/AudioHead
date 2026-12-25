#include "core/head_rig.h"

#include <algorithm>
#include <cmath>

#include "core/arbiters.h"
#include "core/common.h"

namespace ah {

bool MenuPausesHead(const HeadTrackingParams& p, const std::string& menu) {
    for (const auto& m : p.pauseMenus)
        if (EqualsIgnoreCaseAscii(m, menu)) return true;
    return false;
}

Mat3 Mat3::Identity() { return Mat3{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}; }

Mat3 Mul(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            float s = 0;
            for (int k = 0; k < 3; ++k) s += a.m[i][k] * b.m[k][j];
            r.m[i][j] = s;
        }
    return r;
}

Mat3 Transpose(const Mat3& a) {
    Mat3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r.m[i][j] = a.m[j][i];
    return r;
}

Mat3 RowRotation(float ax, float ay, float az, float angle) {
    const float n = std::sqrt(ax * ax + ay * ay + az * az);
    if (!(n > 1e-6f)) return Mat3::Identity();
    ax /= n;
    ay /= n;
    az /= n;
    const float c = std::cos(angle), s = std::sin(angle), t = 1 - c;
    // Rodrigues para vetores-coluna (v' = R v) ...
    const Mat3 r{{{t * ax * ax + c, t * ax * ay - s * az, t * ax * az + s * ay},
                  {t * ax * ay + s * az, t * ay * ay + c, t * ay * az - s * ax},
                  {t * ax * az - s * ay, t * ay * az + s * ax, t * az * az + c}}};
    // ... e a transposta para vetores-linha (v' = v M).
    return Transpose(r);
}

Mat3 LocalForWorldRotation(MatrixConvention c, const Mat3& local, const Mat3& parentWorld, const Mat3& q) {
    if (c == MatrixConvention::Columns) {
        // W = P L; eixos nas colunas; giro físico R = q^T: W' = R W => L' = P^T q^T P L
        return Mul(Mul(Mul(Transpose(parentWorld), Transpose(q)), parentWorld), local);
    }
    // W = L P; eixos nas linhas: W' = W q => L' = L P q P^T
    return Mul(Mul(Mul(local, parentWorld), q), Transpose(parentWorld));
}

bool WorldRotatedBy(MatrixConvention c, const Mat3& before, const Mat3& after, const Mat3& q, float tol) {
    const Mat3 expect = c == MatrixConvention::Columns ? Mul(Transpose(q), before) : Mul(before, q);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (!(std::fabs(expect.m[i][j] - after.m[i][j]) <= tol)) return false;
    return true;
}

void ForwardOf(MatrixConvention c, const Mat3& w, float& fx, float& fy, float& fz) {
    if (c == MatrixConvention::Columns) {
        fx = w.m[0][1];
        fy = w.m[1][1];
        fz = w.m[2][1];
    } else {
        fx = w.m[1][0];
        fy = w.m[1][1];
        fz = w.m[1][2];
    }
}

// ------------------------------------------------------------------ mola
float SmoothDamp(float current, float target, float& velocity, float smoothTime, float maxSpeed, float dt) {
    if (!(dt > 0.0f)) return current;
    smoothTime = std::max(0.0001f, smoothTime);
    const float omega = 2.0f / smoothTime;
    const float x = omega * dt;
    const float e = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
    float change = current - target;
    const float original = target;
    const float maxChange = std::max(0.0f, maxSpeed) * smoothTime;
    change = std::min(maxChange, std::max(-maxChange, change));
    target = current - change;
    const float temp = (velocity + omega * change) * dt;
    velocity = (velocity - omega * temp) * e;
    float out = target + (change + temp) * e;
    if ((original - current > 0.0f) == (out > original)) {  // não ultrapassa o alvo
        out = original;
        velocity = 0.0f;
    }
    return out;
}

// ------------------------------------------------------------------ mira
namespace {
float Clamp(float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); }
}  // namespace

AimResult AimAtPoint(float fwdX, float fwdY, float hx, float hy, float hz, float px, float py, float pz,
                     const HeadTrackingParams& p) {
    AimResult r;
    const float dx = px - hx, dy = py - hy, dz = pz - hz;
    const float horiz = std::hypot(dx, dy);
    if (!(horiz > 1.0f) || !std::isfinite(dz)) return r;
    r.active = true;
    r.yaw = SignedYawTo(fwdX, fwdY, dx, dy);
    if (p.invertYaw) r.yaw = -r.yaw;
    r.yaw = Clamp(r.yaw, -p.maxYaw, p.maxYaw);
    r.pitch = Clamp(std::atan2(dz, horiz), -p.maxPitchDown, p.maxPitchUp);
    return r;
}

AimResult AimFromCamera(const CameraAimInput& in, CameraAimState& st, const HeadTrackingParams& p) {
    constexpr float kHysteresis = 0.15f;
    AimResult r;
    const float tx = in.camX - in.headX, ty = in.camY - in.headY, tz = in.camZ - in.headZ;
    const float horizCam = std::hypot(tx, ty);
    const float camYaw = horizCam > 1.0f ? SignedYawTo(in.fwdX, in.fwdY, tx, ty) : 0.0f;
    if (p.lookAtCamera && horizCam > 1.0f) {
        const float limit = st.eyeContact ? p.eyeContactAngle + kHysteresis : p.eyeContactAngle;
        st.eyeContact = std::fabs(camYaw) <= limit;
    } else {
        st.eyeContact = false;
    }
    float yaw = 0, pitch = 0;
    bool active = false;
    if (st.eyeContact) {
        yaw = camYaw;
        pitch = std::atan2(tz, horizCam);
        active = true;
    } else {
        const float horizF = std::hypot(in.camFwdX, in.camFwdY);
        if (horizF > 0.05f) {
            const float dirYaw = SignedYawTo(in.fwdX, in.fwdY, in.camFwdX, in.camFwdY);
            const float limit = st.active ? p.cameraMaxAngle + kHysteresis : p.cameraMaxAngle;
            active = std::fabs(dirYaw) <= limit;
            yaw = dirYaw;
            pitch = std::atan2(in.camFwdZ, horizF);
        }
    }
    st.active = active;
    if (!active || !std::isfinite(yaw) || !std::isfinite(pitch)) return r;
    r.active = true;
    if (p.invertYaw) yaw = -yaw;
    r.yaw = Clamp(yaw, -p.maxYaw, p.maxYaw);
    r.pitch = Clamp(pitch, -p.maxPitchDown, p.maxPitchUp);
    return r;
}

// ------------------------------------------------------------------ distribuição
const char* HeadBoneName(int bone) {
    static const char* kNames[kHeadBoneCount] = {"SPINE2", "Chest", "Neck", "Head"};
    return (bone >= 0 && bone < kHeadBoneCount) ? kNames[bone] : "?";
}

void HeadShares(const HeadTrackingParams& p, const std::array<bool, kHeadBoneCount>& avail,
                std::array<float, kHeadBoneCount>& yawShare, std::array<float, kHeadBoneCount>& pitchShare) {
    const float raw[kHeadBoneCount] = {p.shareSpine, p.shareChest, p.shareNeck, p.shareHead};
    const float rawPitch[kHeadBoneCount] = {0.0f, 0.0f, 0.4f, 0.6f};  // pitch só em pescoço e cabeça
    float sy = 0, sp = 0;
    for (int b = 0; b < kHeadBoneCount; ++b) {
        if (!avail[b]) continue;
        sy += std::max(0.0f, raw[b]);
        sp += rawPitch[b];
    }
    for (int b = 0; b < kHeadBoneCount; ++b) {
        yawShare[b] = (avail[b] && sy > 0) ? std::max(0.0f, raw[b]) / sy : 0.0f;
        pitchShare[b] = (avail[b] && sp > 0) ? rawPitch[b] / sp : 0.0f;
    }
}

void HeadAimSolver::Update(const AimResult& aim, const std::array<bool, kHeadBoneCount>& avail, float dt,
                           const HeadTrackingParams& p) {
    if (!(dt > 0.0f) || !std::isfinite(dt)) return;
    dt = std::min(dt, 0.1f);  // quadro longo (carregamento) não vira salto
    std::array<float, kHeadBoneCount> ys{}, ps{};
    HeadShares(p, avail, ys, ps);
    // Zona morta suave: o alvo segurado acompanha sem degraus o que passa da zona e,
    // dentro dela, só se arrasta devagar. Tremor (respiração, balanço da animação)
    // não chega à cabeça; mudanças reais chegam sem atraso perceptível.
    const float creep = 1.0f - std::exp(-2.0f * dt);
    auto follow = [&](float& held, float want) {
        if (!aim.active) {
            held = 0.0f;
            return;
        }
        const float d = want - held;
        if (std::fabs(d) > p.deadZone) held = want - std::copysign(p.deadZone, d);
        held += (want - held) * creep;
    };
    follow(heldYaw_, aim.yaw);
    follow(heldPitch_, aim.pitch);
    const float base = aim.active ? p.smoothTime : p.releaseTime;
    // A cabeça chega primeiro; pescoço, peito e coluna acompanham com atraso crescente.
    const float lagFactor[kHeadBoneCount] = {p.bodyLag, 1.0f + (p.bodyLag - 1.0f) * 0.8f,
                                             1.0f + (p.bodyLag - 1.0f) * 0.4f, 1.0f};
    for (int b = 0; b < kHeadBoneCount; ++b) {
        const float t = base * lagFactor[b];
        yaw_[b] = SmoothDamp(yaw_[b], heldYaw_ * ys[b], yawVel_[b], t, std::max(0.5f, p.maxSpeed * ys[b]), dt);
        pitch_[b] = SmoothDamp(pitch_[b], heldPitch_ * ps[b], pitchVel_[b], t, std::max(0.5f, p.maxSpeed * ps[b]), dt);
        if (!aim.active) {
            if (std::fabs(yaw_[b]) < 1e-3f) yaw_[b] = yawVel_[b] = 0.0f;
            if (std::fabs(pitch_[b]) < 1e-3f) pitch_[b] = pitchVel_[b] = 0.0f;
        }
    }
}

void HeadAimSolver::Snap() {
    yaw_.fill(0.0f);
    pitch_.fill(0.0f);
    yawVel_.fill(0.0f);
    pitchVel_.fill(0.0f);
    heldYaw_ = heldPitch_ = 0.0f;
}

float HeadAimSolver::TotalYaw() const {
    float s = 0;
    for (float v : yaw_) s += v;
    return s;
}

float HeadAimSolver::TotalPitch() const {
    float s = 0;
    for (float v : pitch_) s += v;
    return s;
}

bool HeadAimSolver::Neutral() const {
    for (int b = 0; b < kHeadBoneCount; ++b) {
        if (yaw_[b] != 0.0f || pitch_[b] != 0.0f) return false;
    }
    return true;
}

}  // namespace ah
