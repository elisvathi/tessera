#include "OpenFile.hpp"

#ifdef _WIN32
#include <ghc/filesystem.hpp>
#endif

namespace tessera {

std::FILE* openFile(const std::string& path, const char* mode) {
#ifdef _WIN32
    std::wstring wideMode(mode, mode + std::char_traits<char>::length(mode));
    return _wfopen(ghc::filesystem::u8path(path).wstring().c_str(), wideMode.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

bool readWholeFile(const std::string& path, std::string& out) {
    std::FILE* f = openFile(path, "rb");
    if (!f)
        return false;
    out.clear();
    char chunk[16384];
    size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        out.append(chunk, n);
    bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

bool writeWholeFile(const std::string& path, const std::string& bytes) {
    std::FILE* f = openFile(path, "wb");
    if (!f)
        return false;
    bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return std::fclose(f) == 0 && ok;
}

} // namespace tessera
