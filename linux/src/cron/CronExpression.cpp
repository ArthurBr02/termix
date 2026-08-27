#include "cron/CronExpression.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace termix {
namespace {

using Kind = CronExpression::Kind;

std::pair<int, int> range(Kind kind) {
    switch (kind) {
    case Kind::Minute: return {0, 59};
    case Kind::Hour: return {0, 23};
    case Kind::DayOfMonth: return {1, 31};
    case Kind::Month: return {1, 12};
    case Kind::DayOfWeek: return {0, 7};
    }
    return {0, 0};
}

std::string label(Kind kind) {
    switch (kind) {
    case Kind::Minute: return "minute";
    case Kind::Hour: return "heure";
    case Kind::DayOfMonth: return "jour du mois";
    case Kind::Month: return "mois";
    case Kind::DayOfWeek: return "jour de la semaine";
    }
    return {};
}

const std::map<std::string, int>& names(Kind kind) {
    static const std::map<std::string, int> months{
        {"jan", 1}, {"feb", 2}, {"mar", 3}, {"apr", 4}, {"may", 5}, {"jun", 6},
        {"jul", 7}, {"aug", 8}, {"sep", 9}, {"oct", 10}, {"nov", 11}, {"dec", 12},
    };
    static const std::map<std::string, int> weekdays{
        {"sun", 0}, {"mon", 1}, {"tue", 2}, {"wed", 3}, {"thu", 4}, {"fri", 5}, {"sat", 6},
    };
    static const std::map<std::string, int> empty;
    if (kind == Kind::Month) return months;
    if (kind == Kind::DayOfWeek) return weekdays;
    return empty;
}

std::string lowercased(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

std::vector<std::string> splitWhitespace(const std::string& text) {
    std::vector<std::string> result;
    std::istringstream stream(text);
    std::string token;
    while (stream >> token) result.push_back(token);
    return result;
}

std::vector<std::string> splitOn(const std::string& text, char separator) {
    std::vector<std::string> result;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == separator) {
            result.push_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    return result;
}

Result<int, CronExpressionError> parseValue(const std::string& text, Kind kind) {
    const auto trimmedText = trimmed(text);
    if (trimmedText.empty()) return fail(CronExpressionError::emptyField(label(kind)));

    const auto lowered = lowercased(trimmedText);
    if (const auto& map = names(kind); map.count(lowered)) return map.at(lowered);

    for (const char c : trimmedText) {
        if (!std::isdigit(static_cast<unsigned char>(c)) && c != '-' && c != '+') {
            return fail(CronExpressionError::malformedField(label(kind), trimmedText));
        }
    }
    char* end = nullptr;
    const long number = std::strtol(trimmedText.c_str(), &end, 10);
    if (end == trimmedText.c_str() || *end != '\0') {
        return fail(CronExpressionError::malformedField(label(kind), trimmedText));
    }

    const auto [low, high] = range(kind);
    if (number < low || number > high) {
        return fail(CronExpressionError::valueOutOfRange(label(kind), static_cast<int>(number), low, high));
    }
    return static_cast<int>(number);
}

Result<void, CronExpressionError> rejectQuartz(const std::string& text, Kind kind) {
    if (text.find('#') != std::string::npos || text.find('?') != std::string::npos) {
        return fail(CronExpressionError::unsupportedExtension(label(kind), text));
    }
    if (kind == Kind::DayOfMonth || kind == Kind::DayOfWeek) {
        const auto lowered = lowercased(text);
        if (lowered.find('l') != std::string::npos || lowered.find('w') != std::string::npos) {
            std::string current;
            const auto flush = [&]() -> bool {
                const bool isolated = current == "l" || current == "w";
                current.clear();
                return isolated;
            };
            for (const char c : lowered) {
                if (std::isalpha(static_cast<unsigned char>(c))) {
                    current.push_back(c);
                } else if (flush()) {
                    return fail(CronExpressionError::unsupportedExtension(label(kind), text));
                }
            }
            if (flush()) return fail(CronExpressionError::unsupportedExtension(label(kind), text));
        }
    }
    return Result<void, CronExpressionError>::success();
}

std::optional<std::size_t> dashIndex(const std::string& text) {
    const auto index = text.find('-');
    if (index == std::string::npos || index == 0) return std::nullopt;
    return index;
}

Result<std::pair<std::set<int>, bool>, CronExpressionError> parseItemValues(const std::string& item, Kind kind) {
    std::string body = item;
    int step = 1;

    if (const auto slash = item.find('/'); slash != std::string::npos) {
        body = item.substr(0, slash);
        const auto stepText = item.substr(slash + 1);
        char* end = nullptr;
        const long parsed = stepText.empty() ? -1 : std::strtol(stepText.c_str(), &end, 10);
        if (stepText.empty() || end == stepText.c_str() || *end != '\0' || parsed <= 0) {
            return fail(CronExpressionError::invalidStep(label(kind), stepText));
        }
        step = static_cast<int>(parsed);
    }

    int low, high;
    bool isRestricted = true;

    if (body == "*") {
        std::tie(low, high) = range(kind);
        isRestricted = false;
    } else if (const auto dash = dashIndex(body)) {
        auto lowResult = parseValue(body.substr(0, *dash), kind);
        if (!lowResult.ok()) return fail(lowResult.error());
        auto highResult = parseValue(body.substr(*dash + 1), kind);
        if (!highResult.ok()) return fail(highResult.error());
        if (lowResult.value() > highResult.value()) {
            return fail(CronExpressionError::reversedRange(label(kind), item));
        }
        low = lowResult.value();
        high = highResult.value();
    } else {
        auto single = parseValue(body, kind);
        if (!single.ok()) return fail(single.error());
        low = single.value();
        high = step > 1 ? range(kind).second : single.value();
    }

    std::set<int> values;
    for (int v = low; v <= high; v += step) values.insert(v);
    return std::make_pair(values, isRestricted || step > 1);
}

Result<CronExpression::Field, CronExpressionError> parseField(const std::string& text, Kind kind) {
    if (text.empty()) return fail(CronExpressionError::emptyField(label(kind)));
    if (auto quartz = rejectQuartz(text, kind); !quartz.ok()) return fail(quartz.error());

    std::set<int> collected;
    bool isRestricted = false;

    for (const auto& piece : splitOn(text, ',')) {
        if (piece.empty()) return fail(CronExpressionError::malformedField(label(kind), text));
        auto parsed = parseItemValues(piece, kind);
        if (!parsed.ok()) return fail(parsed.error());
        collected.insert(parsed.value().first.begin(), parsed.value().first.end());
        if (parsed.value().second) isRestricted = true;
    }

    if (kind == Kind::DayOfWeek && collected.count(7)) {
        collected.erase(7);
        collected.insert(0);
    }
    return CronExpression::Field{collected, isRestricted};
}

}  // namespace

CronExpressionError CronExpressionError::empty() { return CronExpressionError{Kind::Empty, 0, {}, {}, 0, 0, 0}; }
CronExpressionError CronExpressionError::wrongFieldCount(int found) {
    return CronExpressionError{Kind::WrongFieldCount, found, {}, {}, 0, 0, 0};
}
CronExpressionError CronExpressionError::unknownShortcut(std::string text) {
    return CronExpressionError{Kind::UnknownShortcut, 0, {}, std::move(text), 0, 0, 0};
}
CronExpressionError CronExpressionError::emptyField(std::string field) {
    return CronExpressionError{Kind::EmptyField, 0, std::move(field), {}, 0, 0, 0};
}
CronExpressionError CronExpressionError::malformedField(std::string field, std::string text) {
    return CronExpressionError{Kind::MalformedField, 0, std::move(field), std::move(text)};
}
CronExpressionError CronExpressionError::valueOutOfRange(std::string field, int value, int low, int high) {
    return CronExpressionError{Kind::ValueOutOfRange, 0, std::move(field), {}, value, low, high};
}
CronExpressionError CronExpressionError::invalidStep(std::string field, std::string text) {
    return CronExpressionError{Kind::InvalidStep, 0, std::move(field), std::move(text)};
}
CronExpressionError CronExpressionError::reversedRange(std::string field, std::string text) {
    return CronExpressionError{Kind::ReversedRange, 0, std::move(field), std::move(text)};
}
CronExpressionError CronExpressionError::unsupportedExtension(std::string field, std::string text) {
    return CronExpressionError{Kind::UnsupportedExtension, 0, std::move(field), std::move(text)};
}

std::string CronExpressionError::message() const {
    switch (kind) {
    case Kind::Empty: return "Expression vide.";
    case Kind::WrongFieldCount:
        return "Une expression cron a cinq champs, celle-ci en a " + std::to_string(found) + ".";
    case Kind::UnknownShortcut: return "Raccourci inconnu : « " + text + " ».";
    case Kind::EmptyField: return "Le champ « " + field + " » est vide.";
    case Kind::MalformedField: return "« " + text + " » n'est pas une valeur valide pour le champ « " + field + " ».";
    case Kind::ValueOutOfRange:
        return std::to_string(value) + " est hors de l'intervalle " + std::to_string(rangeLow) + "–" +
               std::to_string(rangeHigh) + " du champ « " + field + " ».";
    case Kind::InvalidStep:
        return "Le pas « " + text + " » du champ « " + field + " » doit être un entier positif.";
    case Kind::ReversedRange:
        return "L'intervalle « " + text + " » du champ « " + field + " » va à l'envers.";
    case Kind::UnsupportedExtension:
        return "« " + text + " » est une extension Quartz, que cron ne connaît pas. Le champ « " + field +
               " » l'ignorerait silencieusement.";
    }
    return {};
}

Result<CronExpression, CronExpressionError> CronExpression::parse(const std::string& text) {
    const auto input = trimmed(text);
    if (input.empty()) return fail(CronExpressionError::empty());

    if (input.front() == '@') {
        const auto lowered = lowercased(input);
        if (lowered == "@reboot") {
            auto expr = parse("* * * * *");
            if (!expr.ok()) return expr;
            auto result = expr.value();
            result.isRebootOnly = true;
            return result;
        }
        if (lowered == "@yearly" || lowered == "@annually") return parse("0 0 1 1 *");
        if (lowered == "@monthly") return parse("0 0 1 * *");
        if (lowered == "@weekly") return parse("0 0 * * 0");
        if (lowered == "@daily" || lowered == "@midnight") return parse("0 0 * * *");
        if (lowered == "@hourly") return parse("0 * * * *");
        return fail(CronExpressionError::unknownShortcut(input));
    }

    const auto fields = splitWhitespace(input);
    if (fields.size() != 5) return fail(CronExpressionError::wrongFieldCount(static_cast<int>(fields.size())));

    auto minute = parseField(fields[0], Kind::Minute);
    if (!minute.ok()) return fail(minute.error());
    auto hour = parseField(fields[1], Kind::Hour);
    if (!hour.ok()) return fail(hour.error());
    auto dayOfMonth = parseField(fields[2], Kind::DayOfMonth);
    if (!dayOfMonth.ok()) return fail(dayOfMonth.error());
    auto month = parseField(fields[3], Kind::Month);
    if (!month.ok()) return fail(month.error());
    auto dayOfWeek = parseField(fields[4], Kind::DayOfWeek);
    if (!dayOfWeek.ok()) return fail(dayOfWeek.error());

    CronExpression result;
    result.minute = minute.value();
    result.hour = hour.value();
    result.dayOfMonth = dayOfMonth.value();
    result.month = month.value();
    result.dayOfWeek = dayOfWeek.value();
    result.isRebootOnly = false;
    return result;
}

bool CronExpression::isValid(const std::string& text) { return parse(text).ok(); }

bool CronExpression::matchesDay(int monthValue, int dayValue, int weekdayValue) const {
    if (!month.values.count(monthValue)) return false;
    const bool dayMatches = dayOfMonth.values.count(dayValue) > 0;
    const bool weekdayMatches = dayOfWeek.values.count(weekdayValue) > 0;

    if (dayOfMonth.isRestricted && dayOfWeek.isRestricted) return dayMatches || weekdayMatches;
    if (dayOfMonth.isRestricted) return dayMatches;
    if (dayOfWeek.isRestricted) return weekdayMatches;
    return true;
}

namespace {

struct TzGuard {
    std::optional<std::string> previous;

    explicit TzGuard(const std::string& zone) {
        if (const char* tz = std::getenv("TZ")) previous = tz;
        setenv("TZ", zone.c_str(), 1);
        tzset();
    }

    ~TzGuard() {
        if (previous) setenv("TZ", previous->c_str(), 1); else unsetenv("TZ");
        tzset();
    }
};

std::time_t startOfDay(std::time_t moment) {
    std::tm local{};
    localtime_r(&moment, &local);
    local.tm_hour = 0;
    local.tm_min = 0;
    local.tm_sec = 0;
    local.tm_isdst = -1;
    return mktime(&local);
}

std::time_t addOneDay(std::time_t dayStart) {
    std::tm local{};
    localtime_r(&dayStart, &local);
    local.tm_mday += 1;
    local.tm_hour = 0;
    local.tm_min = 0;
    local.tm_sec = 0;
    local.tm_isdst = -1;
    return mktime(&local);
}

}  // namespace

std::vector<std::time_t> CronExpression::next(std::time_t after, const std::string& zoneIdentifier, int count) const {
    if (isRebootOnly || count <= 0) return {};

    const TzGuard guard(zoneIdentifier);

    const std::vector<int> hours(hour.values.begin(), hour.values.end());
    const std::vector<int> minutes(minute.values.begin(), minute.values.end());
    if (hours.empty() || minutes.empty()) return {};

    std::vector<std::time_t> found;
    std::time_t day = startOfDay(after);
    constexpr int searchHorizonInDays = 366 * 8;

    for (int i = 0; i < searchHorizonInDays; ++i) {
        std::tm dayLocal{};
        localtime_r(&day, &dayLocal);
        if (matchesDay(dayLocal.tm_mon + 1, dayLocal.tm_mday, dayLocal.tm_wday)) {
            for (const int candidateHour : hours) {
                for (const int candidateMinute : minutes) {
                    std::tm stamp = dayLocal;
                    stamp.tm_hour = candidateHour;
                    stamp.tm_min = candidateMinute;
                    stamp.tm_sec = 0;
                    stamp.tm_isdst = -1;
                    const std::time_t candidate = mktime(&stamp);
                    if (candidate <= after) continue;

                    std::tm check{};
                    localtime_r(&candidate, &check);
                    if (check.tm_year != dayLocal.tm_year || check.tm_mon != dayLocal.tm_mon ||
                        check.tm_mday != dayLocal.tm_mday) {
                        continue;
                    }

                    found.push_back(candidate);
                    if (static_cast<int>(found.size()) == count) return found;
                }
            }
        }
        day = addOneDay(day);
    }
    return found;
}

// MARK: - Description

namespace {

const std::vector<std::string>& weekdayNames() {
    static const std::vector<std::string> names{
        "dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi",
    };
    return names;
}

const std::vector<std::string>& monthNames() {
    static const std::vector<std::string> names{
        "janvier", "février", "mars",      "avril",   "mai",      "juin",
        "juillet", "août",    "septembre", "octobre", "novembre", "décembre",
    };
    return names;
}

std::string list(const std::vector<std::string>& items) {
    if (items.empty()) return "";
    if (items.size() == 1) return items[0];
    if (items.size() == 2) return items[0] + " et " + items[1];
    std::string result;
    for (std::size_t i = 0; i + 1 < items.size(); ++i) result += items[i] + ", ";
    result.erase(result.size() - 2);
    result += " et " + items.back();
    return result;
}

std::optional<int> uniformStep(const std::vector<int>& values, int low, int high) {
    if (values.size() <= 1 || values.front() != low) return std::nullopt;
    const int step = values[1] - values[0];
    if (step <= 1) return std::nullopt;
    std::vector<int> expected;
    for (int v = low; v <= high; v += step) expected.push_back(v);
    return values == expected ? std::optional<int>(step) : std::nullopt;
}

std::string pad2(int value) {
    char buffer[4];
    std::snprintf(buffer, sizeof(buffer), "%02d", value);
    return buffer;
}

std::string capitalizeFirst(std::string text) {
    if (text.empty()) return text;
    if (static_cast<unsigned char>(text[0]) < 0x80) {
        text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
        return text;
    }
    if (text.size() >= 2 && static_cast<unsigned char>(text[0]) == 0xC3 && static_cast<unsigned char>(text[1]) == 0xA0) {
        text[1] = static_cast<char>(0x80);
    }
    return text;
}

}  // namespace

std::string CronExpression::humanDescription() const {
    if (isRebootOnly) return "À chaque démarrage de la machine.";

    const std::vector<int> minutes(minute.values.begin(), minute.values.end());
    const std::vector<int> hours(hour.values.begin(), hour.values.end());

    std::optional<std::string> timePhrase;
    if (!hour.isRestricted) {
        if (!minute.isRestricted) {
            timePhrase = "toutes les minutes";
        } else if (const auto step = uniformStep(minutes, 0, 59)) {
            timePhrase = "toutes les " + std::to_string(*step) + " minutes";
        } else {
            std::vector<std::string> asText;
            for (const int m : minutes) asText.push_back(std::to_string(m));
            timePhrase = "aux minutes " + list(asText);
        }
    } else if (const auto step = uniformStep(hours, 0, 23); step && minutes.size() == 1 && minutes[0] == 0) {
        timePhrase = "toutes les " + std::to_string(*step) + " heures";
    } else if (minutes.size() == 1) {
        std::vector<std::string> times;
        for (const int h : hours) times.push_back(pad2(h) + " h " + pad2(minutes[0]));
        timePhrase = "à " + list(times);
    } else if (hours.size() == 1) {
        std::vector<std::string> asText;
        for (const int m : minutes) asText.push_back(std::to_string(m));
        timePhrase = "à " + std::to_string(hours[0]) + " h, aux minutes " + list(asText);
    } else {
        std::vector<std::string> hourText, minuteText;
        for (const int h : hours) hourText.push_back(std::to_string(h));
        for (const int m : minutes) minuteText.push_back(std::to_string(m));
        timePhrase = "aux heures " + list(hourText) + " et aux minutes " + list(minuteText);
    }

    std::optional<std::string> dayPhrase;
    {
        std::vector<std::string> days;
        for (const int d : dayOfMonth.values) days.push_back(d == 1 ? "1er" : std::to_string(d));
        std::vector<std::string> weekdays;
        for (const int w : dayOfWeek.values) {
            if (w >= 0 && w < static_cast<int>(weekdayNames().size())) weekdays.push_back(weekdayNames()[static_cast<std::size_t>(w)]);
        }

        if (!dayOfMonth.isRestricted && !dayOfWeek.isRestricted) {
            dayPhrase = "tous les jours";
        } else if (dayOfMonth.isRestricted && !dayOfWeek.isRestricted) {
            dayPhrase = "le " + list(days) + " du mois";
        } else if (!dayOfMonth.isRestricted && dayOfWeek.isRestricted) {
            dayPhrase = "le " + list(weekdays);
        } else {
            dayPhrase = "le " + list(days) + " du mois **ou** le " + list(weekdays);
        }
    }

    std::optional<std::string> monthPhrase;
    if (month.isRestricted) {
        std::vector<std::string> months;
        for (const int m : month.values) {
            const int index = m - 1;
            if (index >= 0 && index < static_cast<int>(monthNames().size())) months.push_back(monthNames()[static_cast<std::size_t>(index)]);
        }
        monthPhrase = "en " + list(months);
    }

    std::vector<std::string> parts;
    if (timePhrase) parts.push_back(*timePhrase);
    if (dayPhrase) parts.push_back(*dayPhrase);
    if (monthPhrase) parts.push_back(*monthPhrase);

    std::string sentence;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) sentence += ", ";
        sentence += parts[i];
    }
    sentence = capitalizeFirst(sentence);
    return sentence + ".";
}

}  // namespace termix
