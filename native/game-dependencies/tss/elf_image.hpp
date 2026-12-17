#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dnf { namespace tss {
void* ResolveImport(const char* name);
std::wstring ModuleDirectory();

// The vendor provided only an i386 ELF SDK. This adapter retains its original
// code and relocations and supplies real Windows implementations of OS imports.
// It does not emulate an instruction set or start a Linux process.
class ElfImage {
public:
    ElfImage();
    void Load(const std::wstring& path);
    void* Symbol(const char* name) const;
    std::size_t SymbolSize(const char* name) const;
private:
    std::vector<unsigned char> file_;
    unsigned char* image_;
    std::size_t image_size_;
    const unsigned char* symbols_;
    std::size_t symbol_count_;
    const char* strings_;
    std::size_t strings_size_;
};
} }
