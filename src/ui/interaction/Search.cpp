#include "Search.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace tessera {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

} // namespace

int searchRank(const std::string& name, const std::string& description, const std::string& keywords,
               const std::string& query) {
    std::string title = lower(name), rest = lower(description) + " " + lower(keywords);
    std::istringstream words(lower(query));
    int rank = 5; // the worst word counts, so "verse chords" ranks a clip with both words in its name first
    for (std::string word; words >> word;) {
        size_t at = title.find(word);
        bool startsWord = false;
        for (size_t p = at; p != std::string::npos && !startsWord; p = title.find(word, p + 1))
            startsWord = p == 0 || !std::isalnum(static_cast<unsigned char>(title[p - 1]));
        int fit = at == 0                                ? 4
                  : startsWord                           ? 3
                  : at != std::string::npos              ? 2
                  : rest.find(word) != std::string::npos ? 1
                                                         : 0;
        if (fit == 0)
            return 0;
        rank = std::min(rank, fit);
    }
    return rank;
}

bool searchMatches(const std::string& name, const std::string& description, const std::string& keywords,
                   const std::string& query) {
    return searchRank(name, description, keywords, query) > 0;
}

} // namespace tessera
