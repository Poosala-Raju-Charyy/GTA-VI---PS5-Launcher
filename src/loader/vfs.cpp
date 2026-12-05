#include "vfs.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace ps5_launcher::loader {

namespace {

bool hasPkgMagic(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    char magic[4]{};
    if (!ifs.read(magic, 4)) return false;
    // PlayStation PKG container magic: '\x7FCNT'
    return magic[0] == 0x7F && magic[1] == 'C' && magic[2] == 'N' && magic[3] == 'T';
}

} // namespace

std::string VirtualFileSystem::normalizeVirtualPath(std::string_view path) const {
    std::string s(path);
    std::replace(s.begin(), s.end(), '\\', '/');
    if (s.empty()) return "/";
    if (s.front() != '/') s.insert(s.begin(), '/');
    while (s.size() > 1 && s.back() == '/') {
        s.pop_back();
    }
    return s;
}

core::Result VirtualFileSystem::mountDirectory(std::string_view virtualPrefix, std::string_view hostDirectory) {
    fs::path dir(hostDirectory);
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return core::Result::error(core::StatusCode::NotFound,
                                  "Host directory not found: " + std::string(hostDirectory));
    }

    const std::string normPrefix = normalizeVirtualPath(virtualPrefix);
    mounts_[normPrefix] = MountEntry{normPrefix, fs::weakly_canonical(dir, ec).string(), false};
    return core::Result::success();
}

core::Result VirtualFileSystem::mountPackage(std::string_view virtualPrefix, std::string_view pkgFilePath) {
    fs::path pkg(pkgFilePath);
    std::error_code ec;
    if (!fs::exists(pkg, ec) || !fs::is_regular_file(pkg, ec)) {
        return core::Result::error(core::StatusCode::NotFound,
                                  "Package file not found: " + std::string(pkgFilePath));
    }

    if (!hasPkgMagic(pkg)) {
        return core::Result::error(core::StatusCode::ParseError,
                                  "Invalid or unsupported PKG header: " + std::string(pkgFilePath));
    }

    const std::string normPrefix = normalizeVirtualPath(virtualPrefix);
    // Store parent directory as fallback root when unpacked contents sit alongside or inside mount.
    mounts_[normPrefix] = MountEntry{normPrefix, fs::weakly_canonical(pkg, ec).string(), true};
    return core::Result::success();
}

core::Result VirtualFileSystem::unmount(std::string_view virtualPrefix) {
    const std::string normPrefix = normalizeVirtualPath(virtualPrefix);
    if (mounts_.erase(normPrefix) == 0) {
        return core::Result::error(core::StatusCode::NotFound, "Mount not found: " + normPrefix);
    }
    return core::Result::success();
}

void VirtualFileSystem::clear() {
    mounts_.clear();
}

core::Result VirtualFileSystem::resolveHostPath(std::string_view virtualPath, std::string& outHostPath) const {
    const std::string norm = normalizeVirtualPath(virtualPath);

    const MountEntry* bestMatch = nullptr;
    for (const auto& [prefix, entry] : mounts_) {
        const bool exact = (norm == prefix);
        const bool underPrefix = (norm.size() > prefix.size()) &&
                                 (norm.compare(0, prefix.size(), prefix) == 0) &&
                                 (prefix == "/" || norm[prefix.size()] == '/');
        if (exact || underPrefix) {
            if (!bestMatch || prefix.size() > bestMatch->virtualPrefix.size()) {
                bestMatch = &entry;
            }
        }
    }

    if (!bestMatch) {
        return core::Result::error(core::StatusCode::NotFound, "No VFS mount for path: " + norm);
    }

    std::string rel = norm.substr(bestMatch->virtualPrefix.size());
    while (!rel.empty() && rel.front() == '/') {
        rel.erase(rel.begin());
    }

    fs::path base(bestMatch->hostPath);
    if (bestMatch->isPackageArchive) {
        // If an unpacked sibling directory `<name>_unpacked` exists, resolve into it.
        fs::path unpacked = base.parent_path() / (base.stem().string() + "_unpacked");
        std::error_code ec;
        if (fs::is_directory(unpacked, ec)) {
            base = unpacked;
        } else {
            return core::Result::error(core::StatusCode::Unsupported,
                                      "Direct archive extraction not yet implemented for: " + norm);
        }
    }

    fs::path full = rel.empty() ? base : (base / rel);
    outHostPath = full.string();
    return core::Result::success();
}

bool VirtualFileSystem::exists(std::string_view virtualPath) const {
    std::string resolved;
    if (!resolveHostPath(virtualPath, resolved)) {
        return false;
    }
    std::error_code ec;
    return fs::exists(resolved, ec);
}

core::Result VirtualFileSystem::readFileBytes(std::string_view virtualPath,
                                             std::vector<core::u8>& outBytes) const {
    std::string resolved;
    auto res = resolveHostPath(virtualPath, resolved);
    if (!res) return res;

    std::ifstream ifs(resolved, std::ios::binary | std::ios::ate);
    if (!ifs) {
        return core::Result::error(core::StatusCode::IoError, "Failed to open file: " + resolved);
    }

    const auto size = ifs.tellg();
    if (size < 0) {
        return core::Result::error(core::StatusCode::IoError, "Failed to query size: " + resolved);
    }

    outBytes.resize(static_cast<core::usize>(size));
    ifs.seekg(0, std::ios::beg);
    if (size > 0 && !ifs.read(reinterpret_cast<char*>(outBytes.data()), size)) {
        return core::Result::error(core::StatusCode::IoError, "Failed reading file: " + resolved);
    }

    return core::Result::success();
}

std::vector<MountEntry> VirtualFileSystem::mounts() const {
    std::vector<MountEntry> list;
    list.reserve(mounts_.size());
    for (const auto& [_, entry] : mounts_) {
        list.push_back(entry);
    }
    return list;
}

} // namespace ps5_launcher::loader
