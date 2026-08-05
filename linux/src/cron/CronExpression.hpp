#pragma once

#include "support/Result.hpp"

#include <cstdint>
#include <ctime>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace termix {

struct CronExpressionError {
    enum class Kind {
        Empty,
        WrongFieldCount,
        UnknownShortcut,
        EmptyField,
        MalformedField,
        ValueOutOfRange,
        InvalidStep,
        ReversedRange,
        UnsupportedExtension,
    };

    Kind kind;
    int found = 0;
    std::string field;
    std::string text;
    int value = 0;
    int rangeLow = 0;
    int rangeHigh = 0;

    friend bool operator==(const CronExpressionError&, const CronExpressionError&) = default;

    [[nodiscard]] static CronExpressionError empty();
    [[nodiscard]] static CronExpressionError wrongFieldCount(int found);
    [[nodiscard]] static CronExpressionError unknownShortcut(std::string text);
    [[nodiscard]] static CronExpressionError emptyField(std::string field);
    [[nodiscard]] static CronExpressionError malformedField(std::string field, std::string text);
    [[nodiscard]] static CronExpressionError valueOutOfRange(std::string field, int value, int low, int high);
    [[nodiscard]] static CronExpressionError invalidStep(std::string field, std::string text);
    [[nodiscard]] static CronExpressionError reversedRange(std::string field, std::string text);
    [[nodiscard]] static CronExpressionError unsupportedExtension(std::string field, std::string text);

    [[nodiscard]] std::string message() const;
};

class CronExpression {
public:
    struct Field {
        std::set<int> values;
        bool isRestricted = false;
        friend bool operator==(const Field&, const Field&) = default;
    };

    enum class Kind { Minute, Hour, DayOfMonth, Month, DayOfWeek };

    Field minute;
    Field hour;
    Field dayOfMonth;
    Field month;
    Field dayOfWeek;
    bool isRebootOnly = false;

    friend bool operator==(const CronExpression&, const CronExpression&) = default;

    [[nodiscard]] static Result<CronExpression, CronExpressionError> parse(const std::string& text);
    [[nodiscard]] static bool isValid(const std::string& text);

    [[nodiscard]] std::string humanDescription() const;

    [[nodiscard]] bool matchesDay(int month, int dayOfMonth, int weekday) const;

    /// `zoneIdentifier` : un nom de fuseau IANA (`"Europe/Paris"`, `"UTC"`). Bascule temporairement
    /// la variable d'environnement `TZ` du processus pour la durée du calcul — glibc/libc lisent
    /// alors les mêmes données de fuseau que Foundation, sans dépendance nouvelle.
    [[nodiscard]] std::vector<std::time_t> next(
        std::time_t after, const std::string& zoneIdentifier, int count = 5
    ) const;

private:
    static std::optional<int> nameToValue(Kind kind, const std::string& name);
};

}  // namespace termix
