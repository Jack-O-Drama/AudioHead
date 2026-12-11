#include "core/paths.h"

#include <filesystem>
#include <fstream>
#include <system_error>

namespace ah {

namespace fs = std::filesystem;

namespace {

bool IsReservedDeviceName(std::string_view comp) {
    // Compara a parte antes do primeiro ponto (CON.txt também é reservado).
    std::string_view base = comp.substr(0, comp.find('.'));
    base = TrimAscii(base);
    static const char* kNames[] = {"con", "prn", "aux", "nul", "conin$", "conout$"};
    for (const char* n : kNames) {
        if (EqualsIgnoreCaseAscii(base, n)) return true;
    }
    if (base.size() == 4) {
        const std::string low = ToLowerAscii(base);
        if ((low.compare(0, 3, "com") == 0 || low.compare(0, 3, "lpt") == 0) && low[3] >= '0' && low[3] <= '9') {
            return true;
        }
    }
    return false;
}

}  // namespace

bool IsSafeComponent(std::string_view c) {
    if (c.empty() || c.size() > 120) return false;
    if (c == "." || c == "..") return false;
    if (!IsValidUtf8(c)) return false;
    for (unsigned char ch : c) {
        if (ch < 0x20 || ch == 0x7F) return false;
        if (ch == '<' || ch == '>' || ch == ':' || ch == '"' || ch == '/' || ch == '\\' || ch == '|' || ch == '?' ||
            ch == '*') {
            return false;
        }
    }
    if (c.back() == '.' || c.back() == ' ' || c.front() == ' ') return false;
    if (IsReservedDeviceName(c)) return false;
    return true;
}

std::optional<std::string> NormalizeDataRelative(std::string_view in) {
    if (in.empty() || in.size() > 240) return std::nullopt;
    if (!IsValidUtf8(in)) return std::nullopt;
    if (in[0] == '/' || in[0] == '\\') return std::nullopt;  // absoluto ou UNC
    if (in.find(':') != std::string_view::npos) return std::nullopt;  // C:\, fluxo alternativo
    std::string out;
    out.reserve(in.size());
    size_t start = 0;
    while (start <= in.size()) {
        size_t end = start;
        while (end < in.size() && in[end] != '/' && in[end] != '\\') ++end;
        std::string_view comp = in.substr(start, end - start);
        const bool last = end >= in.size();
        if (comp.empty()) {
            if (last && !out.empty()) break;  // separador final é tolerado
            return std::nullopt;               // componente vazio (a//b)
        }
        if (!IsSafeComponent(comp)) return std::nullopt;
        if (!out.empty()) out.push_back('\\');
        out.append(comp.data(), comp.size());
        if (last) break;
        start = end + 1;
    }
    if (out.empty()) return std::nullopt;
    return out;
}

std::string JoinRel(std::string_view a, std::string_view b) {
    if (a.empty()) return std::string(b);
    if (b.empty()) return std::string(a);
    std::string s(a);
    s.push_back('\\');
    s.append(b.data(), b.size());
    return s;
}

std::string_view ParentOf(std::string_view rel) {
    const size_t p = rel.find_last_of('\\');
    return p == std::string_view::npos ? std::string_view() : rel.substr(0, p);
}

std::string_view FileNameOf(std::string_view rel) {
    const size_t p = rel.find_last_of('\\');
    return p == std::string_view::npos ? rel : rel.substr(p + 1);
}

std::string_view StemOf(std::string_view name) {
    const size_t p = name.find_last_of('.');
    return (p == std::string_view::npos || p == 0) ? name : name.substr(0, p);
}

// ------------------------------------------------------------------ std::filesystem
namespace {

class StdFileSystem final : public IFileSystem {
public:
    explicit StdFileSystem(std::string root) : root_(fs::u8path(root)) {}

    bool IsFile(const std::string& rel) override {
        std::error_code ec;
        return fs::is_regular_file(Full(rel), ec);
    }
    bool IsDirectory(const std::string& rel) override {
        std::error_code ec;
        return fs::is_directory(Full(rel), ec);
    }
    std::optional<FileStamp> Stamp(const std::string& rel) override {
        std::error_code ec;
        const fs::path p = Full(rel);
        if (!fs::is_regular_file(p, ec)) return std::nullopt;
        FileStamp s;
        s.size = fs::file_size(p, ec);
        if (ec) return std::nullopt;
        auto t = fs::last_write_time(p, ec);
        if (ec) return std::nullopt;
        s.mtime = static_cast<int64_t>(t.time_since_epoch().count());
        return s;
    }
    bool ReadFile(const std::string& rel, size_t maxBytes, std::vector<uint8_t>& out) override {
        std::error_code ec;
        const fs::path p = Full(rel);
        if (!fs::is_regular_file(p, ec)) return false;
        const uintmax_t size = fs::file_size(p, ec);
        if (ec || size > maxBytes) return false;
        std::ifstream f(p, std::ios::binary);
        if (!f) return false;
        out.resize(static_cast<size_t>(size));
        if (size && !f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size))) return false;
        // Se o arquivo cresceu durante a leitura, trata como instável.
        return f.gcount() == static_cast<std::streamsize>(size);
    }
    bool ListFiles(const std::string& relDir, std::vector<std::string>& names) override {
        names.clear();
        std::error_code ec;
        fs::directory_iterator it(Full(relDir), ec), end;
        if (ec) return false;
        for (; it != end; it.increment(ec)) {
            if (ec) return false;
            std::error_code ec2;
            if (!it->is_regular_file(ec2)) continue;
            names.push_back(it->path().filename().u8string());
        }
        return true;
    }

private:
    fs::path Full(const std::string& rel) const {
        std::string portable = rel;
#ifndef _WIN32
        for (char& c : portable) {
            if (c == '\\') c = '/';
        }
#endif
        return rel.empty() ? root_ : root_ / fs::u8path(portable);
    }
    fs::path root_;
};

}  // namespace

std::unique_ptr<IFileSystem> MakeStdFileSystem(const std::string& rootUtf8) {
    return std::make_unique<StdFileSystem>(rootUtf8);
}

}  // namespace ah
