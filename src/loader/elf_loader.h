#pragma once

#include "../core/types.h"
#include "nid_resolver.h"

#include <string>
#include <string_view>
#include <vector>

namespace ps5_launcher::loader {

struct LoadedSegment {
    core::u64 virtualAddr = 0;
    core::u64 memSize = 0;
    core::u64 fileSize = 0;
    core::u32 flags = 0;
};

struct ImportedSymbol {
    core::u64 nid = 0;
    std::string resolvedName;
    std::string moduleName;
    bool resolved = false;
};

struct LoadedBinary {
    std::string virtualPath;
    bool is64Bit = true;
    core::u64 entryPoint = 0;
    std::vector<LoadedSegment> segments;
    std::vector<ImportedSymbol> imports;
};

class ElfLoader {
public:
    core::Result loadFromMemory(std::string_view virtualPath,
                                const std::vector<core::u8>& bytes,
                                const NidResolver& resolver,
                                LoadedBinary& outBinary) const;
};

} // namespace ps5_launcher::loader
