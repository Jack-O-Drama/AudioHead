#include "core/config.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/paths.h"

#define TOML_EXCEPTIONS 0
#define TOML_ENABLE_FORMATTERS 0
#include <toml++/toml.hpp>

namespace ah {

namespace {

std::string ParseErrorText(const toml::parse_error& e) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), " (linha %u, coluna %u)", static_cast<unsigned>(e.source().begin.line),
                  static_cast<unsigned>(e.source().begin.column));
    return std::string(e.description()) + buf;
}

Result<toml::table> ParseToml(std::string_view text) {
    text = StripUtf8Bom(text);
    if (!IsValidUtf8(text)) return Result<toml::table>::Fail("TOML não é UTF-8 válido");
    toml::parse_result res = toml::parse(text);
    if (!res) return Result<toml::table>::Fail("TOML inválido: " + ParseErrorText(res.error()));
    return Result<toml::table>::Ok(std::move(res).table());
}

std::optional<double> Number(const toml::node& n) {
    if (n.is_integer()) return static_cast<double>(*n.value<int64_t>());
    if (n.is_floating_point()) return *n.value<double>();
    return std::nullopt;
}

bool IsHex8(std::string_view s) {
    if (s.size() != 8) return false;
    for (char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    return true;
}

bool IsGroupOrSlotName(std::string_view s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-' ||
              c == '.')) {
            return false;
        }
    }
    return true;
}

bool IsLanguageCode(std::string_view s) {
    // xx, xxx, xx-yy, xx-yyyy... só [a-z0-9-], sem hífen nas pontas
    if (s.size() < 2 || s.size() > 16 || s.front() == '-' || s.back() == '-') return false;
    for (char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

std::string SanitizeCaption(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (char ch : in) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '\r') continue;
        if (c == '\t') {
            out.push_back(' ');
            continue;
        }
        if (c < 0x20 && c != '\n') continue;
        if (c == 0x7F) continue;
        out.push_back(ch);
    }
    return std::string(TrimAscii(out));
}

}  // namespace

// ------------------------------------------------------------------ AudioHead.toml
Result<Config> ParseConfig(std::string_view text) {
    auto parsed = ParseToml(text);
    if (!parsed.ok) return Result<Config>::Fail(parsed.error);
    const toml::table& root = parsed.value;
    Config cfg;
    std::vector<std::string> errors;
    auto err = [&](std::string s) { errors.push_back(std::move(s)); };

    static const char* kKnownSections[] = {"groups", "slots", "actors", "captions", "lipsync", "limits", "log",
                                           "headtracking", "hello"};
    for (auto&& [k, v] : root) {
        bool known = false;
        for (const char* s : kKnownSections) known = known || k.str() == s;
        if (!known) cfg.warnings.push_back("seção desconhecida ignorada: " + std::string(k.str()));
        else if (!v.is_table()) err("[" + std::string(k.str()) + "] precisa ser uma tabela");
    }

    if (const toml::table* t = root["groups"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string name(k.str());
            auto n = Number(v);
            if (!IsGroupOrSlotName(name)) err("[groups] nome inválido: " + name);
            else if (!n || !std::isfinite(*n) || *n < 0.0 || *n > 4.0) err("[groups] " + name + " precisa ser número entre 0 e 4");
            else if (!cfg.groups.emplace(ToLowerAscii(name), static_cast<float>(*n)).second) err("[groups] duplicado (maiúsculas): " + name);
        }
    }

    if (const toml::table* t = root["slots"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string name(k.str());
            const std::string* s = v.is_string() ? &v.as_string()->get() : nullptr;
            if (!IsGroupOrSlotName(name)) {
                err("[slots] nome inválido: " + name);
                continue;
            }
            if (!s) {
                err("[slots] " + name + " precisa ser texto");
                continue;
            }
            auto norm = NormalizeDataRelative(*s);
            if (!norm) {
                err("[slots] " + name + ": pasta inválida (use caminho relativo a Data, sem '..')");
                continue;
            }
            if (!cfg.slots.emplace(ToLowerAscii(name), *norm).second) err("[slots] duplicado (maiúsculas ASCII): " + name);
        }
    }

    if (const toml::table* t = root["actors"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string key(k.str());
            const std::string* s = v.is_string() ? &v.as_string()->get() : nullptr;
            if (!s || !IsGroupOrSlotName(*s)) {
                err("[actors] " + key + " precisa apontar para um nome de slot");
                continue;
            }
            const std::string slot = ToLowerAscii(*s);
            if (!cfg.slots.count(slot)) {
                err("[actors] " + key + " aponta para slot inexistente: " + *s);
                continue;
            }
            if (EqualsIgnoreCaseAscii(key, "default")) {
                cfg.defaultSlot = slot;
            } else if (IsHex8(key)) {
                const uint32_t id = static_cast<uint32_t>(std::stoul(key, nullptr, 16));
                if (!cfg.actors.emplace(id, slot).second) err("[actors] FormID duplicado: " + key);
            } else {
                err("[actors] chave precisa ter 8 hexadecimais (FormID completo) ou ser 'default': " + key);
            }
        }
    }

    if (const toml::table* t = root["captions"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string key(k.str());
            if (key == "enable") {
                if (!v.is_boolean()) err("[captions] enable precisa ser true/false");
                else cfg.captions.enable = *v.value<bool>();
            } else if (key == "language") {
                const std::string lang = v.is_string() ? NormalizeLanguageCode(v.as_string()->get()) : std::string();
                if (lang != "auto" && !IsLanguageCode(lang)) err("[captions] language precisa ser 'auto' ou código como 'pt'");
                else cfg.captions.language = lang;
            } else if (key == "hud") {
                const std::string hud = v.is_string() ? ToLowerAscii(v.as_string()->get()) : std::string();
                if (hud != "vanilla" && hud != "none") err("[captions] hud precisa ser 'vanilla' ou 'none'");
                else cfg.captions.hud = hud;
            } else {
                cfg.warnings.push_back("[captions] chave desconhecida: " + key);
            }
        }
    }

    if (const toml::table* t = root["lipsync"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string key(k.str());
            if (key == "enable" || key == "amplitude_fallback") {
                if (!v.is_boolean()) {
                    err("[lipsync] " + key + " precisa ser true/false");
                    continue;
                }
                (key == "enable" ? cfg.lipsync.enable : cfg.lipsync.amplitudeFallback) = *v.value<bool>();
            } else {
                cfg.warnings.push_back("[lipsync] chave desconhecida: " + key);
            }
        }
    }

    if (const toml::table* t = root["limits"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string key(k.str());
            auto n = v.is_integer() ? v.value<int64_t>() : std::nullopt;
            if (key == "max_wav_mib" || key == "max_fuz_mib") {
                if (!n || *n < 1 || *n > 256) {
                    err("[limits] " + key + " precisa ser inteiro entre 1 e 256");
                    continue;
                }
                (key == "max_wav_mib" ? cfg.limits.maxWavBytes : cfg.limits.maxFuzBytes) =
                    static_cast<size_t>(*n) * 1024u * 1024u;
            } else {
                cfg.warnings.push_back("[limits] chave desconhecida: " + key);
            }
        }
    }

    if (const toml::table* t = root["log"].as_table()) {
        if (auto lv = (*t)["level"].value<std::string>()) {
            const std::string l = ToLowerAscii(*lv);
            if (l == "debug") cfg.logLevel = LogLevel::Debug;
            else if (l == "info") cfg.logLevel = LogLevel::Info;
            else if (l == "warn") cfg.logLevel = LogLevel::Warn;
            else if (l == "error") cfg.logLevel = LogLevel::Error;
            else err("[log] level precisa ser debug, info, warn ou error");
        }
    }

    if (const toml::table* t = root["headtracking"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string key(k.str());
            auto n = Number(v);
            auto range = [&](float lo, float hi, float& dst) {
                if (!n || *n < lo || *n > hi) err("[headtracking] " + key + " fora da faixa");
                else dst = static_cast<float>(*n);
            };
            auto flag = [&](bool& dst) {
                if (!v.is_boolean()) err("[headtracking] " + key + " precisa ser true/false");
                else dst = *v.value<bool>();
            };
            auto& h = cfg.headTracking;
            if (key == "max_distance") range(64.0f, 8192.0f, h.maxDistance);
            else if (key == "max_yaw") range(0.05f, 2.4f, h.maxYaw);
            else if (key == "max_yaw_weapon") range(0.0f, 1.2f, h.maxYawWeapon);
            else if (key == "max_pitch_up") range(0.0f, 1.0f, h.maxPitchUp);
            else if (key == "max_pitch_down") range(0.0f, 1.0f, h.maxPitchDown);
            else if (key == "camera_max_pitch") {  // nome antigo: vale para cima e para baixo
                range(0.0f, 1.0f, h.maxPitchUp);
                h.maxPitchDown = h.maxPitchUp;
            }
            else if (key == "eye_contact_angle") range(0.0f, 3.14f, h.eyeContactAngle);
            else if (key == "camera_max_angle") range(0.5f, 3.14f, h.cameraMaxAngle);
            else if (key == "smooth_time") range(0.02f, 2.0f, h.smoothTime);
            else if (key == "release_time") range(0.02f, 3.0f, h.releaseTime);
            else if (key == "body_lag") range(1.0f, 4.0f, h.bodyLag);
            else if (key == "max_speed") range(0.5f, 30.0f, h.maxSpeed);
            else if (key == "dead_zone") range(0.0f, 0.3f, h.deadZone);
            else if (key == "share_spine") range(0.0f, 1.0f, h.shareSpine);
            else if (key == "share_chest") range(0.0f, 1.0f, h.shareChest);
            else if (key == "share_neck") range(0.0f, 1.0f, h.shareNeck);
            else if (key == "share_head") range(0.0f, 1.0f, h.shareHead);
            else if (key == "aim_rate") {  // nome antigo: taxa 1/s vira tempo da mola
                range(0.5f, 30.0f, h.aimRate);
                if (n && *n >= 0.5 && *n <= 30.0) h.smoothTime = std::min(2.0f, std::max(0.02f, 1.2f / h.aimRate));
            }
            else if (key == "release_rate") {
                range(0.5f, 30.0f, h.releaseRate);
                if (n && *n >= 0.5 && *n <= 30.0) h.releaseTime = std::min(3.0f, std::max(0.02f, 2.0f / h.releaseRate));
            }
            else if (key == "look_at_camera") flag(h.lookAtCamera);
            else if (key == "follow_camera") flag(h.followCamera);
            else if (key == "follow_with_weapon_drawn") flag(h.followWithWeaponDrawn);
            else if (key == "follow_in_combat") flag(h.followInCombat);
            else if (key == "pause_menus") {
                const toml::array* arr = v.as_array();
                std::vector<std::string> menus;
                bool good = arr != nullptr;
                if (arr) {
                    for (auto&& item : *arr) {
                        auto name = item.value<std::string>();
                        if (!name || name->empty() || name->size() > 64) {
                            good = false;
                            break;
                        }
                        menus.push_back(*name);
                    }
                }
                if (!good) err("[headtracking] pause_menus precisa ser uma lista de nomes de menu, ex.: [\"LooksMenu\"]");
                else h.pauseMenus = std::move(menus);
            }
            else if (key == "invert_yaw") {
                flag(h.invertYaw);
            } else cfg.warnings.push_back("[headtracking] chave desconhecida: " + key);
        }
    }

    {
        const auto& h = cfg.headTracking;
        if (h.shareSpine + h.shareChest + h.shareNeck + h.shareHead <= 0.0f)
            err("[headtracking] share_* somam zero: a cabeça não teria movimento");
    }

    if (const toml::table* t = root["hello"].as_table()) {
        for (auto&& [k, v] : *t) {
            const std::string key(k.str());
            if (key == "catalog") {
                auto sv = v.value<std::string>();
                auto norm = sv ? NormalizeDataRelative(*sv) : std::nullopt;
                if (!norm || !EndsWithIgnoreCaseAscii(*norm, ".toml")) err("[hello] catalog precisa ser um .toml relativo a Data");
                else cfg.helloCatalog = *norm;
            } else if (key == "capture") {
                if (!v.is_boolean()) err("[hello] capture precisa ser true/false");
                else cfg.hello.capture = *v.value<bool>();
            } else if (key == "speaker_max_distance") {
                auto n = Number(v);
                if (!n || *n < 50.0 || *n > 4096.0) err("[hello] speaker_max_distance fora de 50..4096");
                else cfg.hello.speakerMaxDistance = static_cast<float>(*n);
            } else {
                cfg.warnings.push_back("[hello] chave desconhecida: " + key);
            }
        }
    }

    if (!errors.empty()) {
        std::string all;
        for (auto& e : errors) all += (all.empty() ? "" : "; ") + e;
        return Result<Config>::Fail(all);
    }
    return Result<Config>::Ok(std::move(cfg));
}

// ------------------------------------------------------------------ legendas
std::string NormalizeLanguageCode(std::string_view code) {
    std::string s = ToLowerAscii(TrimAscii(code));
    for (char& c : s) {
        if (c == '_') c = '-';
    }
    return s;
}

std::string MapGameLanguage(std::string_view sLanguage) {
    const std::string s = NormalizeLanguageCode(sLanguage);
    if (s == "ptbr") return "pt-br";
    if (s == "esmx") return "es-mx";
    if (s == "cn") return "zh-cn";
    if (s.empty()) return "en";
    return s;
}

Result<CaptionMap> ParseCaptionSidecar(std::string_view text) {
    auto parsed = ParseToml(text);
    if (!parsed.ok) return Result<CaptionMap>::Fail(parsed.error);
    CaptionMap map;
    for (auto&& [k, v] : parsed.value) {
        const std::string code = NormalizeLanguageCode(k.str());
        if (!IsLanguageCode(code) || !v.is_string()) continue;  // ignora entradas que não são legenda
        const std::string& raw = v.as_string()->get();
        if (raw.size() > 2000) continue;
        std::string clean = SanitizeCaption(raw);
        if (!clean.empty()) map[code] = std::move(clean);
    }
    if (map.empty()) return Result<CaptionMap>::Fail("nenhuma legenda válida");
    return Result<CaptionMap>::Ok(std::move(map));
}

std::optional<std::string> ResolveCaption(const CaptionMap& map, std::string_view language) {
    const std::string full = NormalizeLanguageCode(language);
    std::vector<std::string> tries;
    if (!full.empty()) tries.push_back(full);
    const size_t dash = full.find('-');
    if (dash != std::string::npos) tries.push_back(full.substr(0, dash));
    tries.push_back("en");
    for (const auto& t : tries) {
        auto it = map.find(t);
        if (it != map.end()) return it->second;
    }
    return std::nullopt;
}

// ------------------------------------------------------------------ LookupAudioStem
bool IsValidAudioStem(std::string_view stem) {
    if (!IsSafeComponent(stem) || stem.size() > 100) return false;
    const size_t dot = stem.find_last_of('.');
    if (dot != std::string_view::npos) {
        const std::string ext = ToLowerAscii(stem.substr(dot + 1));
        static const char* kBlocked[] = {"wav", "fuz", "xwm", "lip", "toml", "exe", "dll", "bat", "cmd", "com",
                                         "ps1", "psm1", "vbs", "vbe", "js", "jse", "wsf", "wsh", "msi", "scr",
                                         "pif", "cpl", "hta", "jar", "py", "lnk", "reg", "sys"};
        for (const char* b : kBlocked) {
            if (ext == b) return false;
        }
    }
    return true;
}

Result<std::map<std::string, std::string>> ParseStemMap(std::string_view text) {
    using R = Result<std::map<std::string, std::string>>;
    auto parsed = ParseToml(text);
    if (!parsed.ok) return R::Fail(parsed.error);
    std::map<std::string, std::string> out;
    for (auto&& [k, v] : parsed.value) {
        if (!v.is_string()) continue;  // só pares chave = "texto" no nível raiz
        out.emplace(std::string(k.str()), v.as_string()->get());
    }
    return R::Ok(std::move(out));
}

// ------------------------------------------------------------------ NearbyDiscoveryMarker
bool IsValidScopeKey(std::string_view s) {
    const size_t slash = s.find('/');
    if (slash == std::string_view::npos || slash == 0 || s.find('/', slash + 1) != std::string_view::npos) return false;
    const std::string_view plugin = s.substr(0, slash);
    const std::string_view id = s.substr(slash + 1);
    if (!IsSafeComponent(plugin)) return false;
    if (!(EndsWithIgnoreCaseAscii(plugin, ".esm") || EndsWithIgnoreCaseAscii(plugin, ".esp") ||
          EndsWithIgnoreCaseAscii(plugin, ".esl"))) {
        return false;
    }
    if (id.empty() || id.size() > 8) return false;  // FormID local cabe em 24 bits (<= 16777215)
    uint64_t v = 0;
    for (char c : id) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    return v <= 0xFFFFFFu;
}

Result<DiscoveryMap> ParseDiscoveryMap(std::string_view text) {
    auto parsed = ParseToml(text);
    if (!parsed.ok) return Result<DiscoveryMap>::Fail(parsed.error);
    DiscoveryMap out;
    for (auto&& [scope, node] : parsed.value) {
        const toml::table* t = node.as_table();
        if (!t || !IsValidScopeKey(scope.str())) continue;
        auto& list = out[std::string(scope.str())];
        for (auto&& [key, val] : *t) {
            const toml::array* a = val.as_array();
            if (!a || a->size() != 4 || key.str().empty()) continue;
            float f[4];
            bool ok = true;
            for (size_t i = 0; i < 4 && ok; ++i) {
                auto n = Number((*a)[i]);
                ok = n && std::isfinite(*n);
                if (ok) f[i] = static_cast<float>(*n);
            }
            if (!ok || !(f[3] > 0.0f)) continue;
            list.push_back({std::string(key.str()), f[0], f[1], f[2], f[3]});
        }
    }
    return Result<DiscoveryMap>::Ok(std::move(out));
}

std::string PickDiscoveryMarker(const std::vector<DiscoveryMarker>& markers, float x, float y, float z) {
    struct Hit {
        const DiscoveryMarker* m;
        double norm;  // distância / raio
    };
    std::vector<Hit> inside;
    for (const auto& m : markers) {
        const double dx = x - m.x, dy = y - m.y, dz = z - m.z;
        const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (d <= m.radius) inside.push_back({&m, d / m.radius});
    }
    if (inside.empty()) return {};
    if (inside.size() == 1) return inside[0].m->key;
    std::sort(inside.begin(), inside.end(), [](const Hit& a, const Hit& b) { return a.norm < b.norm; });
    if (inside[0].norm <= 0.5 * inside[1].norm) return inside[0].m->key;
    return {};  // sobreposição sem evidência suficiente
}

// ------------------------------------------------------------------ catálogo Hello
Result<HelloCatalog> ParseHelloCatalog(std::string_view text) {
    auto parsed = ParseToml(text);
    if (!parsed.ok) return Result<HelloCatalog>::Fail(parsed.error);
    HelloCatalog out;
    const toml::table* infos = parsed.value["info"].as_table();
    if (!infos) return Result<HelloCatalog>::Ok(std::move(out));
    for (auto&& [key, node] : *infos) {
        const toml::table* t = node.as_table();
        if (!t || !IsValidScopeKey(key.str())) continue;
        auto r = (*t)["reaction"].value<int64_t>();
        if (!r || *r < 1 || *r > 14) continue;
        HelloCatalogEntry e;
        e.reaction = static_cast<int>(*r);
        if (auto q = (*t)["quest"].value<std::string>()) {
            if (!IsValidScopeKey(*q)) continue;
            e.requiredQuest = *q;
        }
        out.emplace(std::string(key.str()), std::move(e));
    }
    return Result<HelloCatalog>::Ok(std::move(out));
}

}  // namespace ah
