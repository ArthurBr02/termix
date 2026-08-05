import Foundation

/// Ce qu'une expression cron peut refuser d'être.
enum CronExpressionError: Error, Equatable, CustomStringConvertible {
    case empty
    case wrongFieldCount(found: Int)
    case unknownShortcut(String)
    case emptyField(field: String)
    case malformedField(field: String, text: String)
    case valueOutOfRange(field: String, value: Int, allowed: ClosedRange<Int>)
    case invalidStep(field: String, text: String)
    case reversedRange(field: String, text: String)
    case unsupportedExtension(field: String, text: String)

    var description: String {
        switch self {
        case .empty:
            "Expression vide."
        case let .wrongFieldCount(found):
            "Une expression cron a cinq champs, celle-ci en a \(found)."
        case let .unknownShortcut(text):
            "Raccourci inconnu : « \(text) »."
        case let .emptyField(field):
            "Le champ « \(field) » est vide."
        case let .malformedField(field, text):
            "« \(text) » n'est pas une valeur valide pour le champ « \(field) »."
        case let .valueOutOfRange(field, value, allowed):
            "\(value) est hors de l'intervalle \(allowed.lowerBound)–\(allowed.upperBound) "
                + "du champ « \(field) »."
        case let .invalidStep(field, text):
            "Le pas « \(text) » du champ « \(field) » doit être un entier positif."
        case let .reversedRange(field, text):
            "L'intervalle « \(text) » du champ « \(field) » va à l'envers."
        case let .unsupportedExtension(field, text):
            """
            « \(text) » est une extension Quartz, que cron ne connaît pas. Le champ \
            « \(field) » l'ignorerait silencieusement.
            """
        }
    }
}

/// Une expression cron analysée : les valeurs de chaque champ, et de quoi calculer la suite.
///
/// Type pur. Dialecte Vixie/cronie uniquement : `L`, `W`, `#`, `?` et le champ des secondes sont
/// **refusés**, parce que les accepter produirait une expression que le serveur ignorerait sans
/// rien dire — pire qu'un refus, puisque l'utilisateur croirait sa tâche planifiée.
struct CronExpression: Equatable, Sendable {
    /// Un champ analysé.
    struct Field: Equatable, Sendable {
        /// Valeurs admises, déjà développées.
        var values: Set<Int>
        /// Faux quand le champ vaut `*` : c'est ce qui décide de la règle **OU** entre jour du mois
        /// et jour de la semaine.
        var isRestricted: Bool
    }

    enum Kind: String, Equatable, Sendable, CaseIterable {
        case minute
        case hour
        case dayOfMonth
        case month
        case dayOfWeek

        var range: ClosedRange<Int> {
            switch self {
            case .minute: 0...59
            case .hour: 0...23
            case .dayOfMonth: 1...31
            case .month: 1...12
            // 0 et 7 valent tous deux dimanche, comme dans cron.
            case .dayOfWeek: 0...7
            }
        }

        var label: String {
            switch self {
            case .minute: "minute"
            case .hour: "heure"
            case .dayOfMonth: "jour du mois"
            case .month: "mois"
            case .dayOfWeek: "jour de la semaine"
            }
        }

        var names: [String: Int] {
            switch self {
            case .month:
                [
                    "jan": 1, "feb": 2, "mar": 3, "apr": 4, "may": 5, "jun": 6,
                    "jul": 7, "aug": 8, "sep": 9, "oct": 10, "nov": 11, "dec": 12,
                ]
            case .dayOfWeek:
                ["sun": 0, "mon": 1, "tue": 2, "wed": 3, "thu": 4, "fri": 5, "sat": 6]
            default:
                [:]
            }
        }
    }

    var minute: Field
    var hour: Field
    var dayOfMonth: Field
    var month: Field
    var dayOfWeek: Field
    /// `@reboot` : aucune occurrence n'est calculable, et l'interface doit le dire.
    var isRebootOnly: Bool

    // MARK: - Analyse

    static func parse(_ text: String) throws -> CronExpression {
        let trimmed = text.trimmingCharacters(in: .whitespaces)
        guard !trimmed.isEmpty else { throw CronExpressionError.empty }

        if trimmed.hasPrefix("@") {
            return try parseShortcut(trimmed)
        }

        let fields = trimmed.split(whereSeparator: \.isWhitespace).map(String.init)
        guard fields.count == 5 else {
            throw CronExpressionError.wrongFieldCount(found: fields.count)
        }

        return CronExpression(
            minute: try field(fields[0], as: .minute),
            hour: try field(fields[1], as: .hour),
            dayOfMonth: try field(fields[2], as: .dayOfMonth),
            month: try field(fields[3], as: .month),
            dayOfWeek: try field(fields[4], as: .dayOfWeek),
            isRebootOnly: false
        )
    }

    /// Vrai si l'expression est analysable. Sert à décider si l'éditeur guidé s'ouvre.
    static func isValid(_ text: String) -> Bool {
        (try? parse(text)) != nil
    }

    private static func parseShortcut(_ text: String) throws -> CronExpression {
        switch text.lowercased() {
        case "@reboot":
            var expression = try parse("* * * * *")
            expression.isRebootOnly = true
            return expression
        case "@yearly", "@annually":
            return try parse("0 0 1 1 *")
        case "@monthly":
            return try parse("0 0 1 * *")
        case "@weekly":
            return try parse("0 0 * * 0")
        case "@daily", "@midnight":
            return try parse("0 0 * * *")
        case "@hourly":
            return try parse("0 * * * *")
        default:
            throw CronExpressionError.unknownShortcut(text)
        }
    }

    private static func field(_ text: String, as kind: Kind) throws -> Field {
        guard !text.isEmpty else { throw CronExpressionError.emptyField(field: kind.label) }
        try rejectQuartz(text, in: kind)

        var collected: Set<Int> = []
        var isRestricted = false

        for item in text.split(separator: ",", omittingEmptySubsequences: false) {
            let piece = String(item)
            guard !piece.isEmpty else {
                throw CronExpressionError.malformedField(field: kind.label, text: text)
            }
            let parsed = try values(of: piece, in: kind)
            collected.formUnion(parsed.values)
            if parsed.isRestricted { isRestricted = true }
        }

        // Dimanche s'écrit 0 ou 7 ; on range les deux ensemble pour ne pas avoir à y penser après.
        if kind == .dayOfWeek, collected.contains(7) {
            collected.remove(7)
            collected.insert(0)
        }
        return Field(values: collected, isRestricted: isRestricted)
    }

    /// Refus explicite des extensions Quartz, avec un message qui dit pourquoi.
    private static func rejectQuartz(_ text: String, in kind: Kind) throws {
        let quartz: Set<Character> = ["#", "?"]
        if text.contains(where: quartz.contains) {
            throw CronExpressionError.unsupportedExtension(field: kind.label, text: text)
        }
        // `L` et `W` ne sont des extensions que dans les champs de jour ; ailleurs, une lettre est
        // simplement un nom inconnu, dont le message d'erreur ordinaire parle mieux.
        if kind == .dayOfMonth || kind == .dayOfWeek {
            let lowered = text.lowercased()
            if lowered.contains("l") || lowered.contains("w") {
                // `wed` contient un « w » légitime : on ne refuse que les lettres isolées.
                let isolated = lowered.split(whereSeparator: { !$0.isLetter }).contains {
                    $0 == "l" || $0 == "w"
                }
                if isolated {
                    throw CronExpressionError.unsupportedExtension(field: kind.label, text: text)
                }
            }
        }
    }

    private static func values(
        of item: String, in kind: Kind
    ) throws -> (values: Set<Int>, isRestricted: Bool) {
        var body = item
        var step = 1

        if let slash = item.firstIndex(of: "/") {
            body = String(item[item.startIndex..<slash])
            let stepText = String(item[item.index(after: slash)...])
            guard let parsed = Int(stepText), parsed > 0 else {
                throw CronExpressionError.invalidStep(field: kind.label, text: stepText)
            }
            step = parsed
        }

        let bounds: ClosedRange<Int>
        var isRestricted = true

        if body == "*" {
            bounds = kind.range
            isRestricted = false
        } else if let dash = dashIndex(in: body) {
            let lower = try value(String(body[body.startIndex..<dash]), in: kind)
            let upper = try value(String(body[body.index(after: dash)...]), in: kind)
            guard lower <= upper else {
                throw CronExpressionError.reversedRange(field: kind.label, text: item)
            }
            bounds = lower...upper
        } else {
            let single = try value(body, in: kind)
            // `5/10` n'est pas documenté par Vixie mais cronie l'accepte comme « 5 jusqu'au
            // maximum, par pas de 10 ». Le refuser rejetterait des crontabs qui tournent.
            bounds = step > 1 ? single...kind.range.upperBound : single...single
        }

        let values = Set(stride(from: bounds.lowerBound, through: bounds.upperBound, by: step))
        // Un pas sur un champ non restreint reste une restriction : `*/5` ne veut pas dire « tout ».
        return (values, isRestricted || step > 1)
    }

    /// Position du tiret séparateur, en ignorant un éventuel signe en tête (qui sera de toute
    /// façon refusé plus loin comme valeur hors intervalle).
    private static func dashIndex(in text: String) -> String.Index? {
        guard let index = text.firstIndex(of: "-"), index != text.startIndex else { return nil }
        return index
    }

    private static func value(_ text: String, in kind: Kind) throws -> Int {
        let trimmed = text.trimmingCharacters(in: .whitespaces)
        guard !trimmed.isEmpty else {
            throw CronExpressionError.emptyField(field: kind.label)
        }
        if let named = kind.names[trimmed.lowercased()] {
            return named
        }
        guard let number = Int(trimmed) else {
            throw CronExpressionError.malformedField(field: kind.label, text: trimmed)
        }
        guard kind.range.contains(number) else {
            throw CronExpressionError.valueOutOfRange(
                field: kind.label, value: number, allowed: kind.range
            )
        }
        return number
    }

    // MARK: - Description

    private static let weekdayNames = [
        "dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi",
    ]
    private static let monthNames = [
        "janvier", "février", "mars", "avril", "mai", "juin",
        "juillet", "août", "septembre", "octobre", "novembre", "décembre",
    ]

    /// L'expression dite en français.
    ///
    /// Une expression cron se relit mal et se relit *de travers* : la phrase est là pour qu'on
    /// s'aperçoive d'une erreur avant de l'enregistrer, pas pour décorer.
    var humanDescription: String {
        if isRebootOnly { return "À chaque démarrage de la machine." }
        let sentence = [timePhrase, dayPhrase, monthPhrase]
            .compactMap { $0 }
            .joined(separator: ", ")
        return sentence.prefix(1).uppercased() + sentence.dropFirst() + "."
    }

    private var timePhrase: String? {
        let minutes = minute.values.sorted()
        let hours = hour.values.sorted()

        if !hour.isRestricted {
            if !minute.isRestricted { return "toutes les minutes" }
            if let step = uniformStep(of: minutes, over: 0...59) {
                return "toutes les \(step) minutes"
            }
            return "aux minutes \(list(minutes.map(String.init)))"
        }

        if let step = uniformStep(of: hours, over: 0...23), minutes == [0] {
            return "toutes les \(step) heures"
        }
        if minutes.count == 1, let single = minutes.first {
            let times = hours.map { String(format: "%02d h %02d", $0, single) }
            return "à \(list(times))"
        }
        if hours.count == 1, let single = hours.first {
            return "à \(single) h, aux minutes \(list(minutes.map(String.init)))"
        }
        return "aux heures \(list(hours.map(String.init))) et aux minutes \(list(minutes.map(String.init)))"
    }

    private var dayPhrase: String? {
        let days = dayOfMonth.values.sorted().map { $0 == 1 ? "1er" : String($0) }
        let weekdays = dayOfWeek.values.sorted().compactMap { value -> String? in
            Self.weekdayNames.indices.contains(value) ? Self.weekdayNames[value] : nil
        }

        switch (dayOfMonth.isRestricted, dayOfWeek.isRestricted) {
        case (false, false):
            return "tous les jours"
        case (true, false):
            return "le \(list(days)) du mois"
        case (false, true):
            return "le \(list(weekdays))"
        case (true, true):
            // Le OU de cron, dit tel quel : c'est le piège le plus fréquent des crontabs.
            return "le \(list(days)) du mois **ou** le \(list(weekdays))"
        }
    }

    private var monthPhrase: String? {
        guard month.isRestricted else { return nil }
        let months = month.values.sorted().compactMap { value -> String? in
            let index = value - 1
            return Self.monthNames.indices.contains(index) ? Self.monthNames[index] : nil
        }
        return "en \(list(months))"
    }

    /// Pas régulier d'une suite couvrant tout l'intervalle, `nil` sinon.
    private func uniformStep(of values: [Int], over range: ClosedRange<Int>) -> Int? {
        guard values.count > 1, values.first == range.lowerBound else { return nil }
        let step = values[1] - values[0]
        guard step > 1 else { return nil }
        let expected = Array(stride(from: range.lowerBound, through: range.upperBound, by: step))
        return values == expected ? step : nil
    }

    private func list(_ items: [String]) -> String {
        switch items.count {
        case 0: ""
        case 1: items[0]
        case 2: "\(items[0]) et \(items[1])"
        default: items.dropLast().joined(separator: ", ") + " et " + (items.last ?? "")
        }
    }

    // MARK: - Prochaines exécutions

    /// Nombre de jours explorés avant d'abandonner. Un `0 0 30 2 *` — 30 février — n'arrivera
    /// jamais : mieux vaut rendre une liste vide que boucler.
    private static let searchHorizonInDays = 366 * 8

    /// Les `count` prochaines occurrences, dans le fuseau donné.
    ///
    /// Le fuseau n'est pas un détail d'affichage : « prochaine exécution 03:15 » est un mensonge
    /// sur une machine en UTC, et c'est le genre d'erreur qui fait rater une fenêtre de maintenance.
    func next(after date: Date, in timeZone: TimeZone, count: Int = 5) -> [Date] {
        guard !isRebootOnly, count > 0 else { return [] }

        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = timeZone

        let hours = hour.values.sorted()
        let minutes = minute.values.sorted()
        guard !hours.isEmpty, !minutes.isEmpty else { return [] }

        var found: [Date] = []
        var day = calendar.startOfDay(for: date)

        for _ in 0..<Self.searchHorizonInDays {
            if matches(day: day, in: calendar) {
                let components = calendar.dateComponents([.year, .month, .day], from: day)
                for candidateHour in hours {
                    for candidateMinute in minutes {
                        var stamp = DateComponents()
                        stamp.year = components.year
                        stamp.month = components.month
                        stamp.day = components.day
                        stamp.hour = candidateHour
                        stamp.minute = candidateMinute
                        stamp.second = 0
                        guard let candidate = calendar.date(from: stamp), candidate > date else {
                            continue
                        }
                        // Un changement d'heure peut faire retomber la date construite sur le jour
                        // suivant ; on ne la retient que si elle appartient bien au jour examiné.
                        guard calendar.isDate(candidate, inSameDayAs: day) else { continue }
                        found.append(candidate)
                        if found.count == count { return found }
                    }
                }
            }
            guard let nextDay = calendar.date(byAdding: .day, value: 1, to: day) else { break }
            day = calendar.startOfDay(for: nextDay)
        }
        return found
    }

    /// Quand *jour du mois* et *jour de la semaine* sont tous deux restreints, cron les combine par
    /// un **OU**, pas un ET : `0 0 1 * MON` s'exécute le 1er du mois **et** tous les lundis.
    func matches(day: Date, in calendar: Calendar) -> Bool {
        let components = calendar.dateComponents([.month, .day, .weekday], from: day)
        guard let monthValue = components.month,
              let dayValue = components.day,
              let weekdayValue = components.weekday
        else { return false }

        guard month.values.contains(monthValue) else { return false }

        // `Calendar` numérote dimanche 1, cron le numérote 0.
        let cronWeekday = weekdayValue - 1
        let dayMatches = dayOfMonth.values.contains(dayValue)
        let weekdayMatches = dayOfWeek.values.contains(cronWeekday)

        switch (dayOfMonth.isRestricted, dayOfWeek.isRestricted) {
        case (true, true): return dayMatches || weekdayMatches
        case (true, false): return dayMatches
        case (false, true): return weekdayMatches
        case (false, false): return true
        }
    }
}
