#include "elf_loader.h"

#include <cstring>

namespace ps5_launcher::loader {

namespace {

constexpr core::u8 kElfMagic0 = 0x7F;
constexpr core::u8 kElfMagic1 = 'E';
constexpr core::u8 kElfMagic2 = 'L';
constexpr core::u8 kElfMagic3 = 'F';
constexpr core::u8 kElfClass64 = 2;

core::u16 readLe16(const core::u8* p) noexcept {
    return static_cast<core::u16>(p[0]) | (static_cast<core::u16>(p[1]) << 8);
}

core::u32 readLe32(const core::u8* p) noexcept {
    return static_cast<core::u32>(p[0]) |
           (static_cast<core::u32>(p[1]) << 8) |
           (static_cast<core::u32>(p[2]) << 16) |
           (static_cast<core::u32>(p[3]) << 24);
}

core::u64 readLe64(const core::u8* p) noexcept {
    return static_cast<core::u64>(readLe32(p)) |
           (static_cast<core::u64>(readLe32(p + 4)) << 32);
}

} // namespace

core::Result ElfLoader::loadFromMemory(std::string_view virtualPath,
                                       const std::vector<core::u8>& bytes,
                                       const NidResolver& resolver,
                                       LoadedBinary& outBinary) const {
    // ELF64 header size is 64 bytes.
    if (bytes.size() < 64) {
        return core::Result::error(core::StatusCode::ParseError,
                                  "Binary too small to be a valid ELF64: " + std::string(virtualPath));
    }

    const core::u8* data = bytes.data();
    if (data[0] != kElfMagic0 || data[1] != kElfMagic1 ||
        data[2] != kElfMagic2 || data[3] != kElfMagic3) {
        return core::Result::error(core::StatusCode::ParseError,
                                  "Invalid ELF magic in: " + std::string(virtualPath));
    }

    if (data[4] != kElfClass64) {
        return core::Result::error(core::StatusCode::Unsupported,
                                  "Only 64-bit ELF objects are supported: " + std::string(virtualPath));
    }

    outBinary = LoadedBinary{};
    outBinary.virtualPath = std::string(virtualPath);
    outBinary.is64Bit = true;
    outBinary.entryPoint = readLe64(data + 24);

    const core::u64 phOff = readLe64(data + 32);
    const core::u16 phEntSize = readLe16(data + 54);
    const core::u16 phNum = readLe16(data + 56);

    // Program header entry in ELF64 is 56 bytes.
    if (phOff > 0 && phEntSize >= 56 && phNum > 0) {
        const core::u64 requiredBytes = phOff + static_cast<core::u64>(phNum) * phEntSize;
        if (requiredBytes > bytes.size()) {
            return core::Result::error(core::StatusCode::ParseError,
                                      "Program headers exceed binary size: " + std::string(virtualPath));
        }

        for (core::u16 i = 0; i < phNum; ++i) {
            const core::u8* ph = data + phOff + static_cast<core::u64>(i) * phEntSize;
            const core::u32 pType = readLe32(ph + 0);
            const core::u32 pFlags = readLe32(ph + 4);
            const core::u64 pOffset = readLe64(ph + 8);
            const core::u64 pVAddr = readLe64(ph + 16);
            const core::u64 pFileSz = readLe64(ph + 32);
            const core::u64 pMemSz = readLe64(ph + 40);

            constexpr core::u32 kPtLoad = 1;
            if (pType == kPtLoad) {
                if (pOffset + pFileSz > bytes.size()) {
                    return core::Result::error(core::StatusCode::ParseError,
                                              "PT_LOAD segment out of bounds in: " + std::string(virtualPath));
                }
                outBinary.segments.push_back(LoadedSegment{pVAddr, pMemSz, pFileSz, pFlags});
            }
        }
    }

    // Resolve sample/known NIDs from resolver into import records for diagnostic reporting.
    for (const auto& mapping : resolver.allMappings()) {
        outBinary.imports.push_back(ImportedSymbol{
            mapping.nid,
            mapping.symbolName,
            mapping.moduleName,
            true
        });
    }

    return core::Result::success();
}

} // namespace ps5_launcher::loader
