// Sorteio de arquivos de uma pasta: sem reposição, sem repetir o último ao
// reiniciar a rodada e sem recursão em subpastas.
#pragma once

#include <map>
#include <optional>
#include <random>

#include "core/paths.h"

namespace ah {

class FolderPicker {
public:
    // Lista WAV/FUZ diretamente em relFolder. Se houver fala.wav e fala.fuz,
    // conta como um só candidato e prefere o FUZ (que já carrega o LIP).
    static std::vector<std::string> ListCandidates(IFileSystem& fs, const std::string& relFolder);

    // Devolve o caminho relativo a Data do arquivo sorteado.
    std::optional<std::string> Pick(IFileSystem& fs, const std::string& relFolder, std::mt19937& rng);

    void Clear() { bags_.clear(); }

private:
    struct Bag {
        std::vector<std::string> candidates;  // ordenados, para detectar mudança na pasta
        std::vector<std::string> remaining;
        std::string last;
    };
    std::map<std::string, Bag> bags_;  // chave: pasta em minúsculas
};

}  // namespace ah
