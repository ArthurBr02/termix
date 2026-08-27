#include "cron/CrontabDocument.hpp"

#include "support/Sha256.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace termix {

namespace {

bool isSpaceOrTab(char c) { return c == ' ' || c == '\t'; }

std::string trimSpacesAndTabs(std::string_view text) {
    size_t begin = 0;
    while (begin < text.size() && isSpaceOrTab(text[begin])) ++begin;
    size_t end = text.size();
    while (end > begin && isSpaceOrTab(text[end - 1])) --end;
    return std::string(text.substr(begin, end - begin));
}

/// Prochain mot séparé par espaces ou tabulations ; avance `remainder` après le mot trouvé.
std::optional<std::string> nextToken(std::string_view& remainder) {
    size_t begin = 0;
    while (begin < remainder.size() && isSpaceOrTab(remainder[begin])) ++begin;
    remainder = remainder.substr(begin);
    if (remainder.empty()) return std::nullopt;
    size_t end = 0;
    while (end < remainder.size() && !isSpaceOrTab(remainder[end])) ++end;
    const std::string token(remainder.substr(0, end));
    remainder = remainder.substr(end);
    return token.empty() ? std::nullopt : std::make_optional(token);
}

/// `NOM = valeur` en tête de ligne. Vixie les traite comme des affectations, pas des tâches.
std::optional<CrontabDocument::Environment> environment(std::string_view text) {
    const size_t equals = text.find('=');
    if (equals == std::string_view::npos) return std::nullopt;
    const std::string name = trimSpacesAndTabs(text.substr(0, equals));
    if (name.empty()) return std::nullopt;
    const bool validName = std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_';
    });
    if (!validName) return std::nullopt;
    const unsigned char first = static_cast<unsigned char>(name.front());
    if (!(std::isalpha(first) || first == '_')) return std::nullopt;
    const std::string value = trimSpacesAndTabs(text.substr(equals + 1));
    return CrontabDocument::Environment{name, value};
}

CrontabDocument::Kind classify(const std::string& text, CrontabDocument::Dialect dialect) {
    const std::string trimmed = trimSpacesAndTabs(text);
    if (trimmed.empty()) return CrontabDocument::Blank{};
    if (trimmed.front() == '#') return CrontabDocument::Comment{};

    if (auto assignment = environment(trimmed)) return *assignment;

    std::string_view remainder = trimmed;
    std::string schedule;

    if (trimmed.front() == '@') {
        auto token = nextToken(remainder);
        if (!token) return CrontabDocument::Unreadable{"raccourci sans commande"};
        schedule = *token;
    } else {
        std::vector<std::string> fields;
        for (int i = 0; i < 5; ++i) {
            auto token = nextToken(remainder);
            if (!token) return CrontabDocument::Unreadable{"moins de cinq champs d'horaire"};
            fields.push_back(*token);
        }
        for (size_t i = 0; i < fields.size(); ++i) {
            if (i > 0) schedule += ' ';
            schedule += fields[i];
        }
    }

    std::optional<std::string> user;
    if (dialect == CrontabDocument::Dialect::system) {
        auto token = nextToken(remainder);
        if (!token) return CrontabDocument::Unreadable{"utilisateur absent"};
        user = *token;
    }

    const std::string command = trimSpacesAndTabs(remainder);
    if (command.empty()) return CrontabDocument::Unreadable{"commande absente"};

    return CrontabDocument::Entry{schedule, user, command};
}

}  // namespace

bool CrontabDocument::Entry::hasUnescapedPercent() const {
    char previous = '\0';
    for (const char character : command) {
        if (character == '%' && previous != '\\') return true;
        previous = character;
    }
    return false;
}

std::string CrontabDocument::Entry::executedCommand() const {
    if (!hasUnescapedPercent()) return command;
    std::string result;
    char previous = '\0';
    for (const char character : command) {
        if (character == '%' && previous != '\\') break;
        result.push_back(character);
        previous = character;
    }
    return result;
}

CrontabDocument CrontabDocument::parse(std::vector<uint8_t> data, Dialect dialect) {
    std::vector<Row> rows;
    std::string terminator = "\n";
    size_t start = 0;
    int id = 0;

    auto appendRow = [&](size_t contentEnd) {
        size_t end = contentEnd;
        // Un CRLF appartient au terminateur, pas au contenu : le laisser dedans ferait apparaître
        // un `\r` au bout de chaque commande dans l'interface.
        if (end > start && data[end - 1] == 0x0d) {
            end -= 1;
            terminator = "\r\n";
        }
        const ByteRange range{start, end};
        std::string text(data.begin() + static_cast<long>(start), data.begin() + static_cast<long>(end));
        rows.push_back(Row{id, classify(text, dialect), range, std::move(text)});
        id += 1;
    };

    for (size_t index = 0; index < data.size(); ++index) {
        if (data[index] == 0x0a) {
            appendRow(index);
            start = index + 1;
        }
    }
    // Dernière ligne sans saut final : elle existe, et le fichier doit se relire à l'identique.
    if (start < data.size()) appendRow(data.size());

    CrontabDocument document;
    document.dialect_ = dialect;
    document.rows_ = std::move(rows);
    document.lineTerminator_ = terminator;
    document.source_ = std::move(data);
    return document;
}

std::string CrontabDocument::sha256() const { return sha256Hex(source_); }

std::vector<CrontabDocument::Row> CrontabDocument::entries() const {
    std::vector<Row> result;
    for (const auto& row : rows_) {
        if (std::holds_alternative<Entry>(row.kind)) result.push_back(row);
    }
    return result;
}

std::optional<std::vector<uint8_t>> CrontabDocument::patched(int rowID, const std::string& text) const {
    const auto it = std::find_if(rows_.begin(), rows_.end(), [&](const Row& row) { return row.id == rowID; });
    if (it == rows_.end()) return std::nullopt;
    auto result = source_;
    result.erase(
        result.begin() + static_cast<long>(it->range.lowerBound),
        result.begin() + static_cast<long>(it->range.upperBound)
    );
    result.insert(result.begin() + static_cast<long>(it->range.lowerBound), text.begin(), text.end());
    return result;
}

std::optional<std::vector<uint8_t>> CrontabDocument::removing(int rowID) const {
    const auto it = std::find_if(rows_.begin(), rows_.end(), [&](const Row& row) { return row.id == rowID; });
    if (it == rows_.end()) return std::nullopt;

    size_t end = it->range.upperBound;
    if (end < source_.size() && source_[end] == 0x0d) end += 1;
    if (end < source_.size() && source_[end] == 0x0a) {
        end += 1;
    } else if (it->range.lowerBound > 0) {
        // Dernière ligne du fichier : c'est le saut qui la précède qui doit partir, sinon on
        // laisse une ligne vide là où il y avait une tâche.
        size_t start = it->range.lowerBound;
        if (start > 0 && source_[start - 1] == 0x0a) start -= 1;
        if (start > 0 && source_[start - 1] == 0x0d) start -= 1;
        auto result = source_;
        result.erase(result.begin() + static_cast<long>(start), result.begin() + static_cast<long>(end));
        return result;
    }

    auto result = source_;
    result.erase(
        result.begin() + static_cast<long>(it->range.lowerBound), result.begin() + static_cast<long>(end)
    );
    return result;
}

std::vector<uint8_t> CrontabDocument::appending(const std::string& text) const {
    auto result = source_;
    if (!source_.empty() && source_.back() != 0x0a) {
        result.insert(result.end(), lineTerminator_.begin(), lineTerminator_.end());
    }
    result.insert(result.end(), text.begin(), text.end());
    result.insert(result.end(), lineTerminator_.begin(), lineTerminator_.end());
    return result;
}

std::string CrontabDocument::line(const Entry& entry) const {
    switch (dialect_) {
        case Dialect::user:
            return entry.schedule + " " + entry.command;
        case Dialect::system:
            return entry.schedule + " " + entry.user.value_or("root") + " " + entry.command;
    }
    return {};
}

}  // namespace termix
