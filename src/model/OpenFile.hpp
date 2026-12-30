#pragma once

#include <cstdio>
#include <string>

namespace tessera {

/// std::fopen for a UTF-8 path. Windows reads a plain path in the computer's own code page, so a file or folder with
/// an ö in its name would not open there (issue 27). Every file Tessera opens by name goes through this or
/// ghc::filesystem.
std::FILE* openFile(const std::string& path, const char* mode);

/// Reads the whole file into `out`. False when it can't be opened or read.
bool readWholeFile(const std::string& path, std::string& out);

/// Writes `bytes` as the whole file. False when it can't be opened or written.
bool writeWholeFile(const std::string& path, const std::string& bytes);

} // namespace tessera
