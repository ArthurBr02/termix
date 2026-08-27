#include "snippets/SnippetTemplate.hpp"

#include <set>

namespace termix {
namespace {

struct Placeholder {
    std::string name;
    std::size_t start;
    std::size_t end;  // Exclusif, juste après le `}}` fermant.
};

std::string trimSpacesAndTabs(std::string_view text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    const auto last = text.find_last_not_of(" \t");
    return std::string(text.substr(first, last - first + 1));
}

/// Repère les `{{ nom }}` bien formés. Un `{{` jamais refermé n'est pas un trou : c'est du texte,
/// et le remplacer par quoi que ce soit serait une invention.
std::vector<Placeholder> placeholders(const std::string& body) {
    std::vector<Placeholder> found;
    std::size_t index = 0;

    while (true) {
        const auto open = body.find("{{", index);
        if (open == std::string::npos) break;
        const auto close = body.find("}}", open + 2);
        if (close == std::string::npos) break;

        const auto name = trimSpacesAndTabs(std::string_view(body).substr(open + 2, close - (open + 2)));
        // `{{}}` ou `{{ }}` ne nomme rien ; un nom contenant une accolade vient d'une imbrication
        // qu'on ne cherche pas à comprendre.
        if (!name.empty() && name.find('{') == std::string::npos && name.find('}') == std::string::npos) {
            found.push_back(Placeholder{name, open, close + 2});
        }
        index = close + 2;
    }
    return found;
}

}  // namespace

std::vector<std::string> SnippetTemplate::variables(const std::string& body) {
    std::set<std::string> seen;
    std::vector<std::string> found;
    for (const auto& placeholder : placeholders(body)) {
        if (seen.insert(placeholder.name).second) found.push_back(placeholder.name);
    }
    return found;
}

std::string SnippetTemplate::render(const std::string& body, const std::map<std::string, std::string>& values) {
    std::string result;
    std::size_t cursor = 0;

    for (const auto& placeholder : placeholders(body)) {
        result += body.substr(cursor, placeholder.start - cursor);
        const auto value = values.find(placeholder.name);
        if (value != values.end() && !value->second.empty()) {
            result += value->second;
        } else {
            result += body.substr(placeholder.start, placeholder.end - placeholder.start);
        }
        cursor = placeholder.end;
    }
    result += body.substr(cursor);
    return result;
}

}  // namespace termix
