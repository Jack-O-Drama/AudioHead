#include <algorithm>
#include "core/lip.h"
#include <fstream>
#include <iostream>
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    for (int i = 1; i < argc; ++i) {
        std::ifstream input(argv[i], std::ios::binary);
        std::vector<uint8_t> f((std::istreambuf_iterator<char>(input)), {});
        if (f.size() < 12) return 2;
        unsigned size = f[8] | unsigned(f[9]) << 8 | unsigned(f[10]) << 16 | unsigned(f[11]) << 24;
        if (size > f.size() - 12) return 3;
        auto track = ah::ParseLip(f.data()+12, size);
        std::vector<float> weights;
        if (!track || !ah::SampleLipRaw(track.value, 0.35, weights) ||
            !std::any_of(weights.begin(), weights.end(), [](float x){return x > 0.015f;})) return 4;
        std::cout << argv[i] << ' ' << track.value.frames << " frames, first " << track.value.firstFrame << '\n';
    }
}

