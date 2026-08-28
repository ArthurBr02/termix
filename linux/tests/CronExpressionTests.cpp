#include "cron/CronExpression.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>

using namespace termix;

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

std::time_t makeDate(int year, int month, int day, int hour, int minute, const std::string& zone) {
    const TzGuard guard(zone);
    std::tm parts{};
    parts.tm_year = year - 1900;
    parts.tm_mon = month - 1;
    parts.tm_mday = day;
    parts.tm_hour = hour;
    parts.tm_min = minute;
    parts.tm_isdst = -1;
    return mktime(&parts);
}

std::string text(std::time_t moment, const std::string& zone) {
    const TzGuard guard(zone);
    std::tm local{};
    localtime_r(&moment, &local);
    // 64 et non 32 : GCC ne sait pas borner `tm_year` et avertit d'une troncature possible.
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d", local.tm_year + 1900, local.tm_mon + 1,
                  local.tm_mday, local.tm_hour, local.tm_min);
    return buffer;
}

std::vector<std::string> texts(const std::vector<std::time_t>& moments, const std::string& zone) {
    std::vector<std::string> out;
    for (const auto m : moments) out.push_back(text(m, zone));
    return out;
}

const std::string paris = "Europe/Paris";
const std::string utc = "UTC";

}  // namespace

// MARK: - Formes de champs

TEST_CASE("Toutes les minutes", "[CronExpression]") {
    const auto result = CronExpression::parse("* * * * *");
    REQUIRE(result.ok());
    REQUIRE(result.value().minute.values.size() == 60);
    REQUIRE_FALSE(result.value().minute.isRestricted);
    REQUIRE_FALSE(result.value().dayOfWeek.isRestricted);
}

TEST_CASE("Valeur unique", "[CronExpression]") {
    const auto result = CronExpression::parse("15 3 * * *");
    REQUIRE(result.ok());
    REQUIRE(result.value().minute.values == std::set<int>{15});
    REQUIRE(result.value().hour.values == std::set<int>{3});
    REQUIRE(result.value().minute.isRestricted);
}

TEST_CASE("Liste, intervalle et pas", "[CronExpression]") {
    REQUIRE(CronExpression::parse("0,15,30,45 * * * *").value().minute.values == std::set<int>{0, 15, 30, 45});
    std::set<int> nineToSeventeen;
    for (int i = 9; i <= 17; ++i) nineToSeventeen.insert(i);
    REQUIRE(CronExpression::parse("0 9-17 * * *").value().hour.values == nineToSeventeen);
    REQUIRE(CronExpression::parse("*/15 * * * *").value().minute.values == std::set<int>{0, 15, 30, 45});
    REQUIRE(CronExpression::parse("1-30/10 * * * *").value().minute.values == std::set<int>{1, 11, 21});
}

TEST_CASE("Un pas sur un champ étoilé reste une restriction", "[CronExpression]") {
    REQUIRE(CronExpression::parse("*/15 * * * *").value().minute.isRestricted);
}

TEST_CASE("`5/10` — toléré comme cronie le tolère : de 5 au maximum, par pas de 10", "[CronExpression]") {
    REQUIRE(CronExpression::parse("5/10 * * * *").value().minute.values == std::set<int>{5, 15, 25, 35, 45, 55});
}

TEST_CASE("Noms de mois et de jours, insensibles à la casse", "[CronExpression]") {
    REQUIRE(CronExpression::parse("0 0 * JAN *").value().month.values == std::set<int>{1});
    std::set<int> monToFri{1, 2, 3, 4, 5};
    REQUIRE(CronExpression::parse("0 0 * * mon-fri").value().dayOfWeek.values == monToFri);
    REQUIRE(CronExpression::parse("0 0 * * Sun").value().dayOfWeek.values == std::set<int>{0});
}

TEST_CASE("Dimanche s'écrit 0 ou 7, et les deux se rangent ensemble", "[CronExpression]") {
    REQUIRE(CronExpression::parse("0 0 * * 7").value().dayOfWeek.values == std::set<int>{0});
    REQUIRE(CronExpression::parse("0 0 * * 0,7").value().dayOfWeek.values == std::set<int>{0});
}

TEST_CASE("Raccourcis", "[CronExpression]") {
    REQUIRE(CronExpression::parse("@hourly").value() == CronExpression::parse("0 * * * *").value());
    REQUIRE(CronExpression::parse("@daily").value() == CronExpression::parse("0 0 * * *").value());
    REQUIRE(CronExpression::parse("@midnight").value() == CronExpression::parse("0 0 * * *").value());
    REQUIRE(CronExpression::parse("@weekly").value() == CronExpression::parse("0 0 * * 0").value());
    REQUIRE(CronExpression::parse("@monthly").value() == CronExpression::parse("0 0 1 * *").value());
    REQUIRE(CronExpression::parse("@yearly").value() == CronExpression::parse("0 0 1 1 *").value());
    REQUIRE(CronExpression::parse("@annually").value() == CronExpression::parse("0 0 1 1 *").value());
}

// MARK: - Refus

TEST_CASE("Expressions invalides refusées", "[CronExpression]") {
    const auto text = GENERATE(as<std::string>{},
        "", "   ", "* * * *", "* * * * * *", "60 * * * *", "* 24 * * *",
        "* * 0 * *", "* * 32 * *", "* * * 13 *", "* * * * 8",
        "*/0 * * * *", "*/x * * * *", "30-10 * * * *", "abc * * * *",
        "0 0 * * XYZ", "@nawak", "0,,5 * * * *");
    CAPTURE(text);
    REQUIRE_FALSE(CronExpression::parse(text).ok());
    REQUIRE_FALSE(CronExpression::isValid(text));
}

TEST_CASE("Extensions Quartz refusées", "[CronExpression]") {
    const auto text = GENERATE(as<std::string>{},
        "0 0 L * *", "0 0 15W * *", "0 0 * * 6#3", "0 0 ? * MON", "0 0 * * L");
    CAPTURE(text);
    REQUIRE_FALSE(CronExpression::parse(text).ok());
}

TEST_CASE("Le champ des secondes n'existe pas : six champs sont refusés", "[CronExpression]") {
    const auto result = CronExpression::parse("0 0 12 * * ?");
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == CronExpressionError::wrongFieldCount(6));
}

TEST_CASE("Un message d'erreur nomme le champ fautif", "[CronExpression]") {
    const auto result = CronExpression::parse("0 24 * * *");
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == CronExpressionError::valueOutOfRange("heure", 24, 0, 23));
}

// MARK: - Prochaines exécutions

TEST_CASE("Cinq prochaines exécutions d'une tâche quotidienne", "[CronExpression]") {
    const auto expression = CronExpression::parse("15 3 * * *").value();
    const auto start = makeDate(2026, 8, 5, 10, 0, paris);
    const auto next = expression.next(start, paris, 3);
    REQUIRE(texts(next, paris) == std::vector<std::string>{"2026-08-06 03:15", "2026-08-07 03:15", "2026-08-08 03:15"});
}

TEST_CASE("L'occurrence en cours de minute n'est pas rendue : on cherche la suivante", "[CronExpression]") {
    const auto expression = CronExpression::parse("0 * * * *").value();
    const auto start = makeDate(2026, 8, 5, 10, 0, paris);
    const auto next = expression.next(start, paris, 1);
    REQUIRE(texts(next, paris) == std::vector<std::string>{"2026-08-05 11:00"});
}

TEST_CASE("Le fuseau de la machine distante décide, pas celui du Mac", "[CronExpression]") {
    const auto expression = CronExpression::parse("15 3 * * *").value();
    const auto start = makeDate(2026, 8, 5, 10, 0, utc);
    const auto inUTC = expression.next(start, utc, 1);
    const auto inParis = expression.next(start, paris, 1);
    REQUIRE(inUTC != inParis);
    REQUIRE(text(inUTC[0], utc) == "2026-08-06 03:15");
    REQUIRE(text(inParis[0], paris) == "2026-08-06 03:15");
}

TEST_CASE("Jour du mois et jour de semaine se combinent par OU", "[CronExpression]") {
    const auto expression = CronExpression::parse("0 0 1 * MON").value();
    const auto start = makeDate(2026, 8, 27, 12, 0, paris);
    const auto next = expression.next(start, paris, 4);
    REQUIRE(texts(next, paris) == std::vector<std::string>{
        "2026-08-31 00:00", "2026-09-01 00:00", "2026-09-07 00:00", "2026-09-14 00:00",
    });
}

TEST_CASE("Un seul des deux champs restreint : pas de OU, la restriction s'applique seule", "[CronExpression]") {
    const auto expression = CronExpression::parse("0 0 * * MON").value();
    const auto start = makeDate(2026, 8, 27, 12, 0, paris);
    const auto next = expression.next(start, paris, 2);
    REQUIRE(texts(next, paris) == std::vector<std::string>{"2026-08-31 00:00", "2026-09-07 00:00"});
}

TEST_CASE("@reboot n'a aucune occurrence calculable", "[CronExpression]") {
    const auto expression = CronExpression::parse("@reboot").value();
    REQUIRE(expression.isRebootOnly);
    REQUIRE(expression.next(std::time(nullptr), paris, 5).empty());
}

TEST_CASE("Une date impossible ne boucle pas et ne rend rien", "[CronExpression]") {
    const auto expression = CronExpression::parse("0 0 30 2 *").value();
    REQUIRE(expression.next(makeDate(2026, 1, 1, 0, 0, paris), paris, 1).empty());
}

TEST_CASE("Le 29 février n'arrive que les années bissextiles", "[CronExpression]") {
    const auto expression = CronExpression::parse("0 12 29 2 *").value();
    const auto next = expression.next(makeDate(2026, 3, 1, 0, 0, paris), paris, 2);
    REQUIRE(texts(next, paris) == std::vector<std::string>{"2028-02-29 12:00", "2032-02-29 12:00"});
}

// MARK: - Phrase en français

TEST_CASE("L'expression se dit en français", "[CronExpression]") {
    REQUIRE(CronExpression::parse("* * * * *").value().humanDescription() == "Toutes les minutes, tous les jours.");
    REQUIRE(CronExpression::parse("*/5 * * * *").value().humanDescription() == "Toutes les 5 minutes, tous les jours.");
    REQUIRE(CronExpression::parse("15 3 * * *").value().humanDescription() == "À 03 h 15, tous les jours.");
    REQUIRE(CronExpression::parse("0 */6 * * *").value().humanDescription() == "Toutes les 6 heures, tous les jours.");
    REQUIRE(CronExpression::parse("30 9 * * MON").value().humanDescription() == "À 09 h 30, le lundi.");
    REQUIRE(CronExpression::parse("0 0 1 * *").value().humanDescription() == "À 00 h 00, le 1er du mois.");
    REQUIRE(CronExpression::parse("0 4 * 1,7 *").value().humanDescription() ==
            "À 04 h 00, tous les jours, en janvier et juillet.");
    REQUIRE(CronExpression::parse("0 8,20 * * *").value().humanDescription() == "À 08 h 00 et 20 h 00, tous les jours.");
}

TEST_CASE("Le OU entre jour du mois et jour de semaine est dit explicitement", "[CronExpression]") {
    const auto sentence = CronExpression::parse("0 0 1 * MON").value().humanDescription();
    REQUIRE(sentence.find("ou") != std::string::npos);
    REQUIRE(sentence.find("1er du mois") != std::string::npos);
    REQUIRE(sentence.find("lundi") != std::string::npos);
}

TEST_CASE("@reboot se dit sans prétendre à une heure", "[CronExpression]") {
    REQUIRE(CronExpression::parse("@reboot").value().humanDescription() == "À chaque démarrage de la machine.");
}

// MARK: - Changements d'heure

TEST_CASE("Passage à l'heure d'été : l'heure qui n'existe pas ne produit pas de doublon", "[CronExpression]") {
    const auto expression = CronExpression::parse("30 2 * * *").value();
    const auto next = expression.next(makeDate(2027, 3, 26, 12, 0, paris), paris, 3);
    const auto rendered = texts(next, paris);
    REQUIRE(rendered.size() == 3);
    REQUIRE(rendered[0] == "2027-03-27 02:30");
    REQUIRE(std::set<std::string>(rendered.begin(), rendered.end()).size() == rendered.size());
    REQUIRE(std::is_sorted(rendered.begin(), rendered.end()));
}

TEST_CASE("Retour à l'heure d'hiver : une heure doublée ne rend qu'une occurrence par jour", "[CronExpression]") {
    const auto expression = CronExpression::parse("30 2 * * *").value();
    const auto next = expression.next(makeDate(2027, 10, 30, 12, 0, paris), paris, 3);
    REQUIRE(texts(next, paris) == std::vector<std::string>{
        "2027-10-31 02:30", "2027-11-01 02:30", "2027-11-02 02:30",
    });
}
