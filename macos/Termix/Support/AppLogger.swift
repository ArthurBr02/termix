import Foundation
import OSLog

/// Points d'entrée de journalisation, un par domaine.
///
/// Règle non négociable n°2 : aucun secret dans les logs. `Logger` traite par défaut les
/// interpolations non littérales comme privées ; ne jamais forcer `privacy: .public` sur un
/// chemin, un nom d'utilisateur ou quoi que ce soit venant d'une session.
enum AppLogger {
    private static let subsystem = Bundle.main.bundleIdentifier ?? "com.arthurbratigny.Termix"

    static let app = Logger(subsystem: subsystem, category: "app")
    static let grid = Logger(subsystem: subsystem, category: "grid")
    static let terminal = Logger(subsystem: subsystem, category: "terminal")
    static let ssh = Logger(subsystem: subsystem, category: "ssh")
    static let sftp = Logger(subsystem: subsystem, category: "sftp")
    static let store = Logger(subsystem: subsystem, category: "store")
}
