#pragma once

#include "../core/types.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ps5_launcher::loader {

struct MountEntry {
    std::string virtualPrefix; // e.g., "/app0"
    std::string hostPath;      // Host directory or archive path
    bool isPackageArchive = false;
};

class VirtualFileSystem {
public:
    core::Result mountDirectory(std::string_view virtualPrefix, std::string_view hostDirectory);
    core::Result mountPackage(std::string_view virtualPrefix, std::string_view pkgFilePath);
    core::Result unmount(std::string_view virtualPrefix);
    void clear();

    bool exists(std::string_view virtualPath) const;
    core::Result resolveHostPath(std::string_view virtualPath, std::string& outHostPath) const;
    core::Result readFileBytes(std::string_view virtualPath, std::vector<core::u8>& outBytes) const;

    std::vector<MountEntry> mounts() const;

private:
    std::string normalizeVirtualPath(std::string_view path) const;

    std::unordered_map<std::string, MountEntry> mounts_;
};

} // namespace ps5_launcher::loader
