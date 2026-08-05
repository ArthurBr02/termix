import Foundation

/// Exécute un programme hors shell et rend tout ce qu'il a écrit.
///
/// `Process` n'est pas `Sendable`. Il est donc enfermé dans cet acteur et n'en sort jamais : c'est
/// ce qui permet au minuteur de le tuer sans avoir à contourner la concurrence stricte par un
/// `@unchecked Sendable`.
///
/// Les sorties ne transitent pas par des `Pipe` mais par des fichiers temporaires **délités dès
/// leur ouverture** : le descripteur reste valide, plus rien n'est visible dans le système de
/// fichiers, et surtout il n'y a pas d'interblocage possible — un tampon de pipe plein suspend le
/// processus fils pendant qu'on attend sa mort, et la commande ne se terminerait jamais.
actor ProcessRunner {
    struct Output: Sendable {
        var status: Int32
        var standardOutput: Data
        var standardError: Data

        var isSuccess: Bool { status == 0 }

        var outputText: String {
            String(decoding: standardOutput, as: UTF8.self)
        }

        /// Ce que le programme a écrit sur `stderr`, débarrassé de ses blancs de fin.
        var errorText: String {
            String(decoding: standardError, as: UTF8.self)
                .trimmingCharacters(in: .whitespacesAndNewlines)
        }
    }

    enum RunError: Error, Equatable, CustomStringConvertible {
        case launchFailed(String)
        case scratchFileUnavailable
        case timedOut

        var description: String {
            switch self {
            case let .launchFailed(reason): "lancement impossible : \(reason)"
            case .scratchFileUnavailable: "impossible de créer un fichier de travail"
            case .timedOut: "la commande n'a pas répondu à temps"
            }
        }
    }

    /// Délai laissé au processus pour mourir de sa belle mort après un SIGTERM.
    private static let killGrace = Duration.seconds(2)

    private var process: Process?
    private var didTimeOut = false

    /// Lance `executable`, attend sa fin, et rend son code de sortie et ses sorties.
    ///
    /// - Parameter arguments: passés tels quels, sans shell ni redécoupage.
    /// - Parameter input: alimente l'entrée standard ; `nil` la branche sur `/dev/null`, pour
    ///   qu'un programme qui la lirait ne reste pas bloqué.
    static func run(
        executable: String,
        arguments: [String],
        input: Data? = nil,
        timeout: Duration = .seconds(30)
    ) async throws(RunError) -> Output {
        try await ProcessRunner().execute(
            executable: executable, arguments: arguments, input: input, timeout: timeout
        )
    }

    private func execute(
        executable: String,
        arguments: [String],
        input: Data?,
        timeout: Duration
    ) async throws(RunError) -> Output {
        let outputHandle = try Self.scratchFile()
        let errorHandle = try Self.scratchFile()
        var inputHandle: FileHandle?
        if let input { inputHandle = try Self.scratchFile(containing: input) }
        defer {
            try? outputHandle.close()
            try? errorHandle.close()
            try? inputHandle?.close()
        }

        let process = Process()
        process.executableURL = URL(filePath: executable)
        process.arguments = arguments
        process.standardOutput = outputHandle
        process.standardError = errorHandle
        process.standardInput = inputHandle ?? FileHandle.nullDevice
        self.process = process

        var launchError: (any Error)?
        let status: Int32 = await withCheckedContinuation { continuation in
            // Le gestionnaire est posé **avant** `run()` : une commande brève peut se terminer
            // avant qu'on ait la main, et Foundation n'appelle pas un gestionnaire arrivé après
            // la mort du processus — on attendrait alors indéfiniment.
            process.terminationHandler = { finished in
                continuation.resume(returning: finished.terminationStatus)
            }
            do {
                try process.run()
                Task { [weak self] in
                    try? await Task.sleep(for: timeout)
                    await self?.expire()
                }
            } catch {
                launchError = error
                process.terminationHandler = nil
                continuation.resume(returning: -1)
            }
        }
        self.process = nil

        if let launchError {
            throw .launchFailed(launchError.localizedDescription)
        }
        if didTimeOut { throw .timedOut }

        return Output(
            status: status,
            standardOutput: Self.contents(of: outputHandle),
            standardError: Self.contents(of: errorHandle)
        )
    }

    /// Le délai est écoulé : on coupe, puis on insiste si le processus fait la sourde oreille.
    private func expire() async {
        guard let process, process.isRunning else { return }
        didTimeOut = true
        process.terminate()

        try? await Task.sleep(for: Self.killGrace)
        guard let survivor = self.process, survivor.isRunning else { return }
        kill(survivor.processIdentifier, SIGKILL)
    }

    // MARK: - Fichiers de travail

    /// Fichier temporaire ouvert puis immédiatement délié : personne d'autre ne peut l'ouvrir, et
    /// il disparaît tout seul à la fermeture du descripteur, même si l'app meurt entre-temps.
    private static func scratchFile(containing data: Data? = nil) throws(RunError) -> FileHandle {
        let path = NSTemporaryDirectory() + "/termix-\(UUID().uuidString)"
        guard FileManager.default.createFile(
            atPath: path, contents: nil, attributes: [.posixPermissions: 0o600]
        ), let handle = FileHandle(forUpdatingAtPath: path) else {
            throw .scratchFileUnavailable
        }
        unlink(path)

        if let data {
            do {
                try handle.write(contentsOf: data)
                try handle.seek(toOffset: 0)
            } catch {
                throw .scratchFileUnavailable
            }
        }
        return handle
    }

    private static func contents(of handle: FileHandle) -> Data {
        do {
            try handle.seek(toOffset: 0)
            return try handle.readToEnd() ?? Data()
        } catch {
            return Data()
        }
    }
}
