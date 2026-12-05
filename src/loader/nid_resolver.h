#pragma once

#include "../core/types.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ps5_launcher::loader {

struct NidMapping {
    core::u64 nid = 0;
    std::string symbolName;
    std::string moduleName;
};

class NidResolver {
public:
    NidResolver();

    void registerMapping(core::u64 nid, std::string symbolName, std::string moduleName = "libkernel");
    bool resolve(core::u64 nid, NidMapping& outMapping) const;
    bool findBySymbol(std::string_view symbolName, NidMapping& outMapping) const;

    // Computes a deterministic 64-bit NID hash from a symbol name when no explicit table entry exists.
    static core::u64 computeSymbolNid(std::string_view symbolName) noexcept;

    core::usize size() const noexcept { return byNid_.size(); }
    std::vector<NidMapping> allMappings() const;

private:
    void seedDefaultSceNids();

    std::unordered_map<core::u64, NidMapping> byNid_;
    std::unordered_map<std::string, core::u64> nameToNid_;
};

} // namespace ps5_launcher::loader
