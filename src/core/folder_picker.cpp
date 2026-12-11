#include "core/folder_picker.h"

#include <algorithm>

namespace ah {

std::vector<std::string> FolderPicker::ListCandidates(IFileSystem& fs, const std::string& relFolder) {
    std::vector<std::string> names;
    if (!fs.ListFiles(relFolder, names)) return {};
    // stem (minúsculas) -> nome escolhido
    std::map<std::string, std::string> byStem;
    for (const auto& n : names) {
        const bool wav = EndsWithIgnoreCaseAscii(n, ".wav");
        const bool fuz = EndsWithIgnoreCaseAscii(n, ".fuz");
        if (!wav && !fuz) continue;
        if (!IsSafeComponent(n)) continue;
        const std::string key = ToLowerAscii(StemOf(n));
        auto it = byStem.find(key);
        if (it == byStem.end()) {
            byStem.emplace(key, n);
        } else if (fuz) {
            it->second = n;  // FUZ tem prioridade sobre WAV de mesmo nome
        }
    }
    std::vector<std::string> out;
    out.reserve(byStem.size());
    for (auto& kv : byStem) out.push_back(kv.second);
    std::sort(out.begin(), out.end());
    return out;
}

std::optional<std::string> FolderPicker::Pick(IFileSystem& fs, const std::string& relFolder, std::mt19937& rng) {
    std::vector<std::string> candidates = ListCandidates(fs, relFolder);
    if (candidates.empty()) return std::nullopt;
    Bag& bag = bags_[ToLowerAscii(relFolder)];
    if (bag.candidates != candidates) {
        // Pasta mudou: recomeça a rodada, mas lembra o último tocado.
        bag.candidates = candidates;
        bag.remaining.clear();
    }
    if (bag.remaining.empty()) {
        bag.remaining = bag.candidates;
        std::shuffle(bag.remaining.begin(), bag.remaining.end(), rng);
        // Nova rodada com alternativas: o primeiro não pode ser o último tocado.
        // remaining é consumido pelo fim (back), então o "primeiro" é o back.
        if (bag.remaining.size() > 1 && bag.remaining.back() == bag.last) {
            std::uniform_int_distribution<size_t> d(0, bag.remaining.size() - 2);
            std::swap(bag.remaining.back(), bag.remaining[d(rng)]);
        }
    }
    std::string chosen = bag.remaining.back();
    bag.remaining.pop_back();
    bag.last = chosen;
    return JoinRel(relFolder, chosen);
}

}  // namespace ah
