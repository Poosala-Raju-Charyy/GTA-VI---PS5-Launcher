#include "nid_resolver.h"

namespace ps5_launcher::loader {

NidResolver::NidResolver() {
    seedDefaultSceNids();
}

core::u64 NidResolver::computeSymbolNid(std::string_view symbolName) noexcept {
    // FNV-1a 64-bit hash used as deterministic fallback NID key.
    constexpr core::u64 kOffsetBasis = 14695981039346656037ULL;
    constexpr core::u64 kPrime = 1099511628211ULL;

    core::u64 hash = kOffsetBasis;
    for (unsigned char ch : symbolName) {
        hash ^= static_cast<core::u64>(ch);
        hash *= kPrime;
    }
    return hash;
}

void NidResolver::registerMapping(core::u64 nid, std::string symbolName, std::string moduleName) {
    NidMapping mapping{nid, std::move(symbolName), std::move(moduleName)};
    nameToNid_[mapping.symbolName] = nid;
    byNid_[nid] = std::move(mapping);
}

bool NidResolver::resolve(core::u64 nid, NidMapping& outMapping) const {
    const auto it = byNid_.find(nid);
    if (it == byNid_.end()) return false;
    outMapping = it->second;
    return true;
}

bool NidResolver::findBySymbol(std::string_view symbolName, NidMapping& outMapping) const {
    const auto it = nameToNid_.find(std::string(symbolName));
    if (it == nameToNid_.end()) return false;
    return resolve(it->second, outMapping);
}

std::vector<NidMapping> NidResolver::allMappings() const {
    std::vector<NidMapping> out;
    out.reserve(byNid_.size());
    for (const auto& [_, m] : byNid_) {
        out.push_back(m);
    }
    return out;
}

void NidResolver::seedDefaultSceNids() {
    const char* kKnownSymbols[][2] = {
        {"sceAudioOutOpen", "libSceAudioOut"},
        {"sceAudioOutClose", "libSceAudioOut"},
        {"sceAudioOutOutput", "libSceAudioOut"},
        {"sceAudioOutSetVolume", "libSceAudioOut"},
        {"scePadInit", "libScePad"},
        {"scePadOpen", "libScePad"},
        {"scePadClose", "libScePad"},
        {"scePadReadState", "libScePad"},
        {"scePadSetLightBar", "libScePad"},
        {"scePadSetVibration", "libScePad"},
        {"sceKernelGetCurrentCpu", "libkernel"},
        {"sceKernelUsleep", "libkernel"}
    };

    for (const auto& row : kKnownSymbols) {
        const std::string_view sym(row[0]);
        registerMapping(computeSymbolNid(sym), std::string(sym), row[1]);
    }
}

} // namespace ps5_launcher::loader
