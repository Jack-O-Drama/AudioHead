// Configuração AudioHead.toml, legendas laterais (fala.toml) e mapas TOML de
// extensão (LookupAudioStem, NearbyDiscoveryMarker, catálogo de Hello).
#pragma once

#include <map>
#include <optional>

#include "core/audio_formats.h"
#include "core/common.h"
#include "core/interfaces.h"
#include "core/lip.h"

namespace ah {

struct CaptionOptions {
    bool enable = true;
    std::string language = "auto";  // "auto" ou código (pt, pt-br, en...)
    std::string hud = "vanilla";    // "vanilla" (campo do HUD) ou "none" (só API)
};

struct LipSyncOptions {
    bool enable = true;
    bool amplitudeFallback = true;  // PCM sem curva: JawOpen (morph 2) por amplitude (aproximação)
};

struct HelloOptions {
    bool capture = true;              // captura em ShowSubtitle (se a assinatura conferir)
    float speakerMaxDistance = 420.0f;
};

struct Config {
    std::map<std::string, float> groups;        // nome em minúsculas -> ganho base
    std::map<std::string, std::string> slots;   // slot em minúsculas -> pasta relativa a Data
    std::map<uint32_t, std::string> actors;     // FormID completo -> slot (minúsculas)
    std::optional<std::string> defaultSlot;     // [actors] default
    CaptionOptions captions;
    LipSyncOptions lipsync;
    HeadTrackingParams headTracking;
    HelloOptions hello;
    AudioLimits limits;
    LogLevel logLevel = LogLevel::Info;
    std::string helloCatalog = "F4SE\\Plugins\\AudioHead\\HelloCatalog.toml";
    std::vector<std::string> warnings;  // chaves desconhecidas etc. (não impedem a troca)
};

// Analisa e valida. Qualquer erro rejeita a configuração inteira.
Result<Config> ParseConfig(std::string_view text);

// ------------------------------------------------------------------ legendas
using CaptionMap = std::map<std::string, std::string>;  // código normalizado -> texto

Result<CaptionMap> ParseCaptionSidecar(std::string_view text);

// "ptbr" -> "pt-br", "esmx" -> "es-mx", "cn" -> "zh-cn"; demais em minúsculas.
std::string MapGameLanguage(std::string_view sLanguage);
std::string NormalizeLanguageCode(std::string_view code);

// Tenta o código completo, depois o idioma base, depois "en".
std::optional<std::string> ResolveCaption(const CaptionMap& map, std::string_view language);

// ------------------------------------------------------------------ mapas
// LookupAudioStem: chave textual exata -> nome base do arquivo.
Result<std::map<std::string, std::string>> ParseStemMap(std::string_view text);
bool IsValidAudioStem(std::string_view stem);

struct DiscoveryMarker {
    std::string key;
    float x = 0, y = 0, z = 0, radius = 0;
};
using DiscoveryMap = std::map<std::string, std::vector<DiscoveryMarker>>;  // scope -> marcadores

Result<DiscoveryMap> ParseDiscoveryMap(std::string_view text);
bool IsValidScopeKey(std::string_view scope);  // "Plugin.esm/1234" (FormID local decimal)
// Candidato inequívoco: único dentro do raio, ou o mais próximo com folga clara
// (distância normalizada <= metade da do segundo). Caso contrário, vazio.
std::string PickDiscoveryMarker(const std::vector<DiscoveryMarker>& markers, float x, float y, float z);

struct HelloCatalogEntry {
    int reaction = 0;            // 1..14
    std::string requiredQuest;   // "Plugin.esm/decimal" ou vazio
};
using HelloCatalog = std::map<std::string, HelloCatalogEntry>;  // "Plugin.esm/decimal" do INFO
Result<HelloCatalog> ParseHelloCatalog(std::string_view text);

}  // namespace ah
