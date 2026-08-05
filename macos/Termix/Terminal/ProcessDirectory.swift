import Darwin
import Foundation

/// Répertoire courant d'un processus local, lu dans le noyau.
///
/// L'OSC 7 est la seule voie possible pour un hôte distant, mais en local il dépend d'une
/// intégration shell : macOS ne charge la sienne que depuis `/etc/zshrc_$TERM_PROGRAM`, donc
/// uniquement sous Terminal.app. Plutôt que de mentir sur `TERM_PROGRAM`, on interroge le noyau —
/// exact, immédiat, et indépendant du shell utilisé.
enum ProcessDirectory {
    static func current(of pid: pid_t) -> String? {
        guard pid > 0 else { return nil }

        var info = proc_vnodepathinfo()
        let size = MemoryLayout<proc_vnodepathinfo>.size
        let written = proc_pidinfo(pid, PROC_PIDVNODEPATHINFO, 0, &info, Int32(size))
        // Le processus a pu mourir entre-temps ; un retour partiel n'est pas exploitable.
        guard written == Int32(size) else { return nil }

        let path = withUnsafeBytes(of: &info.pvi_cdir.vip_path) { buffer in
            String(cString: buffer.baseAddress!.assumingMemoryBound(to: CChar.self))
        }
        return path.isEmpty ? nil : path
    }
}
