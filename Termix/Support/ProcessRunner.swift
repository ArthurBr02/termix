import Foundation

/// Exécute un programme hors shell et rend tout ce qu'il a écrit.
///
/// `Process` est enfermé dans l'acteur — sinon le minuteur ne pourrait pas le tuer sans contourner
/// la concurrence stricte. Les sorties passent par des fichiers temporaires plutôt que par des
/// `Pipe` : un tampon de pipe plein suspendrait le fils pendant qu'on attend sa mort.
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

    /// Arguments passés tels quels, sans shell. Sans `input`, l'entrée standard est `/dev/null`.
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
            // Posé avant `run()` : Foundation n'appelle pas un gestionnaire arrivé après la mort
            // du processus, et une commande brève peut finir avant qu'on ait la main.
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
