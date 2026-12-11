// Validação de caminhos relativos a Data e acesso a arquivos.
#pragma once

#include <memory>
#include <optional>

#include "core/common.h"

namespace ah {

// Normaliza um caminho relativo a Data. Aceita '/' ou '\\' como separador e
// devolve com '\\'. Rejeita: vazio, absoluto (C:, \\, /, \\?\), UNC, '..' ou
// '.', componentes vazios no meio, caracteres reservados do Windows ou de
// controle, nomes de dispositivo (CON, NUL, COM1...), componentes terminados em
// ponto ou espaço, UTF-8 inválido e tamanho acima de 240 bytes.
std::optional<std::string> NormalizeDataRelative(std::string_view in);

// Nome de um único componente (subpasta de categoria, nome base de arquivo).
bool IsSafeComponent(std::string_view name);

// Junta dois caminhos já normalizados.
std::string JoinRel(std::string_view a, std::string_view b);

// Separa pasta e nome do arquivo de um caminho normalizado.
std::string_view ParentOf(std::string_view rel);
std::string_view FileNameOf(std::string_view rel);
std::string_view StemOf(std::string_view fileName);  // sem a última extensão

// ------------------------------------------------------------------ sistema de arquivos
struct FileStamp {
    uint64_t size = 0;
    int64_t mtime = 0;
    bool operator==(const FileStamp& o) const { return size == o.size && mtime == o.mtime; }
    bool operator!=(const FileStamp& o) const { return !(*this == o); }
};

// Abstração sobre o disco, para testes e para a pasta Data real (via MO2/USVFS
// as APIs normais de arquivo já enxergam o VFS).
class IFileSystem {
public:
    virtual ~IFileSystem() = default;
    virtual bool IsFile(const std::string& rel) = 0;
    virtual bool IsDirectory(const std::string& rel) = 0;
    virtual std::optional<FileStamp> Stamp(const std::string& rel) = 0;
    // Lê no máximo maxBytes; falha se o arquivo for maior.
    virtual bool ReadFile(const std::string& rel, size_t maxBytes, std::vector<uint8_t>& out) = 0;
    // Lista apenas arquivos regulares diretamente na pasta (sem recursão).
    virtual bool ListFiles(const std::string& relDir, std::vector<std::string>& names) = 0;
};

// Implementação com std::filesystem sobre uma raiz (a pasta Data).
std::unique_ptr<IFileSystem> MakeStdFileSystem(const std::string& rootUtf8);

}  // namespace ah
