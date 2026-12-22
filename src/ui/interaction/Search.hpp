#pragma once

#include <string>

namespace tessera {

/// Whether a searchable entry matches what was typed: every word of the query is in its name, description or
/// keywords, ignoring case ("delay" finds Echo through its keywords). An empty query matches everything.
bool searchMatches(const std::string& name, const std::string& description, const std::string& keywords,
                   const std::string& query);

/// How well an entry fits what was typed, 0 when it doesn't. Every word typed must be somewhere in the entry; a name
/// that starts with what was typed comes first, then a word of the name, then the rest of the name, then the
/// description and keywords.
int searchRank(const std::string& name, const std::string& description, const std::string& keywords,
               const std::string& query);

} // namespace tessera
