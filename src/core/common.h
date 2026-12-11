// AudioHead.
// Utilidades comuns do núcleo portátil (sem dependência de Windows ou F4SE).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ah {

// ---------------------------------------------------------------- log
enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

using LogSink = std::function<void(LogLevel, const std::string&)>;
void SetLogSink(LogSink sink);
void SetLogLevel(LogLevel level);
LogLevel GetLogLevel();
void Log(LogLevel level, const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

#define AH_DEBUG(...) ::ah::Log(::ah::LogLevel::Debug, __VA_ARGS__)
#define AH_INFO(...) ::ah::Log(::ah::LogLevel::Info, __VA_ARGS__)
#define AH_WARN(...) ::ah::Log(::ah::LogLevel::Warn, __VA_ARGS__)
#define AH_ERROR(...) ::ah::Log(::ah::LogLevel::Error, __VA_ARGS__)

// ---------------------------------------------------------------- texto
std::string ToLowerAscii(std::string_view s);
bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b);
bool EndsWithIgnoreCaseAscii(std::string_view s, std::string_view suffix);
std::string_view TrimAscii(std::string_view s);
bool IsValidUtf8(std::string_view s);
// Remove BOM UTF-8 inicial, se houver.
std::string_view StripUtf8Bom(std::string_view s);

// ---------------------------------------------------------------- resultado
// Resultado simples com mensagem de erro legível (sem exceções no núcleo).
template <class T>
struct Result {
    bool ok = false;
    T value{};
    std::string error;

    static Result Ok(T v) {
        Result r;
        r.ok = true;
        r.value = std::move(v);
        return r;
    }
    static Result Fail(std::string e) {
        Result r;
        r.ok = false;
        r.error = std::move(e);
        return r;
    }
    explicit operator bool() const { return ok; }
};

// ---------------------------------------------------------------- leitura binária
// Leitor com verificação de limites. Toda leitura falha (retorna false) em vez
// de ler fora do buffer; o chamador decide a mensagem.
class ByteReader {
public:
    ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    size_t Pos() const { return pos_; }
    size_t Size() const { return size_; }
    size_t Remaining() const { return size_ - pos_; }
    bool AtEnd() const { return pos_ == size_; }
    const uint8_t* Ptr() const { return data_ + pos_; }

    bool Seek(size_t p) {
        if (p > size_) return false;
        pos_ = p;
        return true;
    }
    bool Skip(size_t n) {
        if (n > Remaining()) return false;
        pos_ += n;
        return true;
    }
    bool ReadBytes(void* out, size_t n) {
        if (n > Remaining()) return false;
        if (n) std::memcpy(out, data_ + pos_, n);
        pos_ += n;
        return true;
    }
    bool PeekU8(uint8_t& v) const {
        if (Remaining() < 1) return false;
        v = data_[pos_];
        return true;
    }
    bool U8(uint8_t& v) { return ReadBytes(&v, 1); }
    bool U16(uint16_t& v) {
        uint8_t b[2];
        if (!ReadBytes(b, 2)) return false;
        v = static_cast<uint16_t>(b[0] | (b[1] << 8));
        return true;
    }
    bool U32(uint32_t& v) {
        uint8_t b[4];
        if (!ReadBytes(b, 4)) return false;
        v = static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8) |
            (static_cast<uint32_t>(b[2]) << 16) | (static_cast<uint32_t>(b[3]) << 24);
        return true;
    }
    bool F32(float& v) {
        uint32_t u;
        if (!U32(u)) return false;
        std::memcpy(&v, &u, 4);
        return true;
    }
    bool FourCC(char out[4]) { return ReadBytes(out, 4); }

private:
    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
};

inline bool FourCCEquals(const char a[4], const char* b) { return std::memcmp(a, b, 4) == 0; }

}  // namespace ah
