// SHA-256 (FIPS 180-4), para registrar no log se o Fallout4.exe é a imagem observada.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace ah {

class Sha256 {
public:
    Sha256();
    void Update(const void* data, size_t len);
    std::string FinalHex();  // maiúsculas

private:
    void Block(const uint8_t* p);
    uint32_t h_[8];
    uint8_t buf_[64];
    size_t used_ = 0;
    uint64_t total_ = 0;
};

std::string Sha256Hex(const void* data, size_t len);

}  // namespace ah
