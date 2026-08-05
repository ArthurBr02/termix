import Foundation
import Testing
@testable import Termix

@Suite("CronExpression")
struct CronExpressionTests {

    private let paris = TimeZone(identifier: "Europe/Paris") ?? .gmt
    private let utc = TimeZone(identifier: "UTC") ?? .gmt

    private func date(
        _ year: Int, _ month: Int, _ day: Int, _ hour: Int = 0, _ minute: Int = 0,
        in zone: TimeZone
    ) -> Date {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = zone
        var components = DateComponents()
        components.year = year
        components.month = month
        components.day = day
        components.hour = hour
        components.minute = minute
        return calendar.date(from: components) ?? .distantPast
    }

    private func text(_ date: Date, in zone: TimeZone) -> String {
        let formatter = DateFormatter()
        formatter.timeZone = zone
        formatter.locale = Locale(identifier: "fr_FR")
        formatter.dateFormat = "yyyy-MM-dd HH:mm"
        return formatter.string(from: date)
    }

    // MARK: - Formes de champs

    @Test("Toutes les minutes")
    func everyMinute() throws {
        let expression = try CronExpression.parse("* * * * *")
        #expect(expression.minute.values.count == 60)
        #expect(expression.minute.isRestricted == false)
        #expect(expression.dayOfWeek.isRestricted == false)
    }

    @Test("Valeur unique")
    func singleValue() throws {
        let expression = try CronExpression.parse("15 3 * * *")
        #expect(expression.minute.values == [15])
        #expect(expression.hour.values == [3])
        #expect(expression.minute.isRestricted)
    }

    @Test("Liste, intervalle et pas")
    func listRangeStep() throws {
        #expect(try CronExpression.parse("0,15,30,45 * * * *").minute.values == [0, 15, 30, 45])
        #expect(try CronExpression.parse("0 9-17 * * *").hour.values == Set(9...17))
        #expect(try CronExpression.parse("*/15 * * * *").minute.values == [0, 15, 30, 45])
        #expect(try CronExpression.parse("1-30/10 * * * *").minute.values == [1, 11, 21])
    }

    @Test("Un pas sur un champ étoilé reste une restriction")
    func stepOnStarIsRestriction() throws {
        #expect(try CronExpression.parse("*/15 * * * *").minute.isRestricted)
    }

    @Test("`5/10` — toléré comme cronie le tolère : de 5 au maximum, par pas de 10")
    func bareValueWithStep() throws {
        #expect(try CronExpression.parse("5/10 * * * *").minute.values == [5, 15, 25, 35, 45, 55])
    }

    @Test("Noms de mois et de jours, insensibles à la casse")
    func names() throws {
        #expect(try CronExpression.parse("0 0 * JAN *").month.values == [1])
        #expect(try CronExpression.parse("0 0 * * mon-fri").dayOfWeek.values == Set(1...5))
        #expect(try CronExpression.parse("0 0 * * Sun").dayOfWeek.values == [0])
    }

    @Test("Dimanche s'écrit 0 ou 7, et les deux se rangent ensemble")
    func sundayIsZeroOrSeven() throws {
        #expect(try CronExpression.parse("0 0 * * 7").dayOfWeek.values == [0])
        #expect(try CronExpression.parse("0 0 * * 0,7").dayOfWeek.values == [0])
    }

    @Test("Raccourcis")
    func shortcuts() throws {
        #expect(try CronExpression.parse("@hourly") == CronExpression.parse("0 * * * *"))
        #expect(try CronExpression.parse("@daily") == CronExpression.parse("0 0 * * *"))
        #expect(try CronExpression.parse("@midnight") == CronExpression.parse("0 0 * * *"))
        #expect(try CronExpression.parse("@weekly") == CronExpression.parse("0 0 * * 0"))
        #expect(try CronExpression.parse("@monthly") == CronExpression.parse("0 0 1 * *"))
        #expect(try CronExpression.parse("@yearly") == CronExpression.parse("0 0 1 1 *"))
        #expect(try CronExpression.parse("@annually") == CronExpression.parse("0 0 1 1 *"))
    }

    // MARK: - Refus

    @Test("Expressions invalides refusées", arguments: [
        "", "   ", "* * * *", "* * * * * *", "60 * * * *", "* 24 * * *",
        "* * 0 * *", "* * 32 * *", "* * * 13 *", "* * * * 8",
        "*/0 * * * *", "*/x * * * *", "30-10 * * * *", "abc * * * *",
        "0 0 * * XYZ", "@nawak", "0,,5 * * * *",
    ])
    func invalidExpressions(_ text: String) {
        #expect(throws: (any Error).self) { try CronExpression.parse(text) }
        #expect(CronExpression.isValid(text) == false)
    }

    /// Les accepter produirait une expression que le serveur ignorerait sans rien dire — pire
    /// qu'un refus, puisque l'utilisateur croirait sa tâche planifiée.
    @Test("Extensions Quartz refusées", arguments: [
        "0 0 L * *", "0 0 15W * *", "0 0 * * 6#3", "0 0 ? * MON", "0 0 * * L",
    ])
    func quartzRejected(_ text: String) {
        #expect(throws: (any Error).self) { try CronExpression.parse(text) }
    }

    @Test("Le champ des secondes n'existe pas : six champs sont refusés")
    func sixFieldsRejected() {
        #expect(throws: CronExpressionError.wrongFieldCount(found: 6)) {
            try CronExpression.parse("0 0 12 * * ?")
        }
    }

    @Test("Un message d'erreur nomme le champ fautif")
    func errorNamesTheField() {
        #expect(throws: CronExpressionError.valueOutOfRange(
            field: "heure", value: 24, allowed: 0...23
        )) {
            try CronExpression.parse("0 24 * * *")
        }
    }

    // MARK: - Prochaines exécutions

    @Test("Cinq prochaines exécutions d'une tâche quotidienne")
    func nextDaily() throws {
        let expression = try CronExpression.parse("15 3 * * *")
        let start = date(2026, 8, 5, 10, 0, in: paris)
        let next = expression.next(after: start, in: paris, count: 3)
        #expect(next.map { text($0, in: paris) } == [
            "2026-08-06 03:15", "2026-08-07 03:15", "2026-08-08 03:15",
        ])
    }

    @Test("L'occurrence en cours de minute n'est pas rendue : on cherche la suivante")
    func strictlyAfter() throws {
        let expression = try CronExpression.parse("0 * * * *")
        let start = date(2026, 8, 5, 10, 0, in: paris)
        let next = expression.next(after: start, in: paris, count: 1)
        #expect(next.map { text($0, in: paris) } == ["2026-08-05 11:00"])
    }

    @Test("Le fuseau de la machine distante décide, pas celui du Mac")
    func timeZoneMatters() throws {
        let expression = try CronExpression.parse("15 3 * * *")
        let start = date(2026, 8, 5, 10, 0, in: utc)
        let inUTC = expression.next(after: start, in: utc, count: 1)
        let inParis = expression.next(after: start, in: paris, count: 1)
        #expect(inUTC != inParis)
        #expect(text(inUTC[0], in: utc) == "2026-08-06 03:15")
        #expect(text(inParis[0], in: paris) == "2026-08-06 03:15")
    }

    /// Le piège classique : cron combine jour du mois et jour de semaine par un **OU**.
    @Test("Jour du mois et jour de semaine se combinent par OU")
    func dayOfMonthOrDayOfWeek() throws {
        let expression = try CronExpression.parse("0 0 1 * MON")
        let start = date(2026, 8, 27, 12, 0, in: paris)
        let next = expression.next(after: start, in: paris, count: 4)
        // 31 août est un lundi, 1er septembre le premier du mois, 7 et 14 des lundis.
        #expect(next.map { text($0, in: paris) } == [
            "2026-08-31 00:00", "2026-09-01 00:00", "2026-09-07 00:00", "2026-09-14 00:00",
        ])
    }

    @Test("Un seul des deux champs restreint : pas de OU, la restriction s'applique seule")
    func onlyDayOfWeekRestricted() throws {
        let expression = try CronExpression.parse("0 0 * * MON")
        let start = date(2026, 8, 27, 12, 0, in: paris)
        let next = expression.next(after: start, in: paris, count: 2)
        #expect(next.map { text($0, in: paris) } == ["2026-08-31 00:00", "2026-09-07 00:00"])
    }

    @Test("@reboot n'a aucune occurrence calculable")
    func rebootHasNoOccurrence() throws {
        let expression = try CronExpression.parse("@reboot")
        #expect(expression.isRebootOnly)
        #expect(expression.next(after: Date(), in: paris, count: 5).isEmpty)
    }

    @Test("Une date impossible ne boucle pas et ne rend rien")
    func impossibleDate() throws {
        let expression = try CronExpression.parse("0 0 30 2 *")
        #expect(expression.next(after: date(2026, 1, 1, in: paris), in: paris, count: 1).isEmpty)
    }

    @Test("Le 29 février n'arrive que les années bissextiles")
    func leapDay() throws {
        let expression = try CronExpression.parse("0 12 29 2 *")
        let next = expression.next(after: date(2026, 3, 1, in: paris), in: paris, count: 2)
        #expect(next.map { text($0, in: paris) } == ["2028-02-29 12:00", "2032-02-29 12:00"])
    }

    // MARK: - Phrase en français

    @Test("L'expression se dit en français")
    func humanDescription() throws {
        #expect(try CronExpression.parse("* * * * *").humanDescription ==
                "Toutes les minutes, tous les jours.")
        #expect(try CronExpression.parse("*/5 * * * *").humanDescription ==
                "Toutes les 5 minutes, tous les jours.")
        #expect(try CronExpression.parse("15 3 * * *").humanDescription ==
                "À 03 h 15, tous les jours.")
        #expect(try CronExpression.parse("0 */6 * * *").humanDescription ==
                "Toutes les 6 heures, tous les jours.")
        #expect(try CronExpression.parse("30 9 * * MON").humanDescription ==
                "À 09 h 30, le lundi.")
        #expect(try CronExpression.parse("0 0 1 * *").humanDescription ==
                "À 00 h 00, le 1er du mois.")
        #expect(try CronExpression.parse("0 4 * 1,7 *").humanDescription ==
                "À 04 h 00, tous les jours, en janvier et juillet.")
        #expect(try CronExpression.parse("0 8,20 * * *").humanDescription ==
                "À 08 h 00 et 20 h 00, tous les jours.")
    }

    /// Le piège le plus fréquent des crontabs mérite d'être dit, pas seulement calculé.
    @Test("Le OU entre jour du mois et jour de semaine est dit explicitement")
    func humanDescriptionSaysOr() throws {
        let sentence = try CronExpression.parse("0 0 1 * MON").humanDescription
        #expect(sentence.contains("ou"))
        #expect(sentence.contains("1er du mois"))
        #expect(sentence.contains("lundi"))
    }

    @Test("@reboot se dit sans prétendre à une heure")
    func humanDescriptionReboot() throws {
        #expect(try CronExpression.parse("@reboot").humanDescription ==
                "À chaque démarrage de la machine.")
    }

    // MARK: - Changements d'heure

    @Test("Passage à l'heure d'été : l'heure qui n'existe pas ne produit pas de doublon")
    func springForward() throws {
        // En 2027, la France passe à l'heure d'été le 28 mars : 02:00 devient 03:00.
        let expression = try CronExpression.parse("30 2 * * *")
        let next = expression.next(after: date(2027, 3, 26, 12, 0, in: paris), in: paris, count: 3)
        let rendered = next.map { text($0, in: paris) }
        #expect(rendered.count == 3)
        #expect(rendered[0] == "2027-03-27 02:30")
        // Le 28 à 02:30 n'existe pas dans ce fuseau ; quelle que soit la date rendue par le
        // calendrier, la suite doit rester croissante et sans répétition.
        #expect(Set(rendered).count == rendered.count)
        #expect(next == next.sorted())
    }

    @Test("Retour à l'heure d'hiver : une heure doublée ne rend qu'une occurrence par jour")
    func fallBack() throws {
        // Le 31 octobre 2027, 03:00 revient à 02:00 : 02:30 existe deux fois.
        let expression = try CronExpression.parse("30 2 * * *")
        let next = expression.next(after: date(2027, 10, 30, 12, 0, in: paris), in: paris, count: 3)
        let rendered = next.map { text($0, in: paris) }
        #expect(rendered == ["2027-10-31 02:30", "2027-11-01 02:30", "2027-11-02 02:30"])
    }
}
