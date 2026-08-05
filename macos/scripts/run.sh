#!/usr/bin/env bash
#
# Compile Termix et le lance, en remplaçant l'instance déjà ouverte.
#
# Usage :
#   ./scripts/run.sh                 compile en Debug et lance
#   ./scripts/run.sh --release       compile en Release
#   ./scripts/run.sh --logs          lance et suit le journal de l'app (Ctrl+C pour rendre la main)
#   ./scripts/run.sh --build-only    compile sans lancer
#   ./scripts/run.sh --clean         vide le dossier de build avant de compiler

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SCHEME=Termix
BUNDLE_ID=com.arthurbratigny.Termix
CONFIGURATION=Debug
FOLLOW_LOGS=0
LAUNCH=1
CLEAN=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --release)    CONFIGURATION=Release ;;
    --debug)      CONFIGURATION=Debug ;;
    --logs)       FOLLOW_LOGS=1 ;;
    --build-only) LAUNCH=0 ;;
    --clean)      CLEAN=1 ;;
    -h|--help)    sed -n '2,12p' "${BASH_SOURCE[0]}" | cut -c3-; exit 0 ;;
    *)            echo "option inconnue : $1" >&2; exit 2 ;;
  esac
  shift
done

cd "$ROOT"

if [[ $CLEAN -eq 1 ]]; then
  echo "==> Nettoyage"
  xcodebuild -scheme "$SCHEME" -configuration "$CONFIGURATION" -destination 'platform=macOS' clean >/dev/null
fi

echo "==> Compilation ($CONFIGURATION)"
# xcodebuild est très bavard ; on ne garde que les erreurs et les avertissements du projet,
# mais on ressort le journal complet si la compilation échoue.
BUILD_LOG="$(mktemp -t termix-build)"
trap 'rm -f "$BUILD_LOG"' EXIT

if ! xcodebuild -scheme "$SCHEME" -configuration "$CONFIGURATION" -destination 'platform=macOS' build \
     >"$BUILD_LOG" 2>&1; then
  grep -E "error:|warning:" "$BUILD_LOG" | sort -u || true
  echo
  echo "!! Compilation échouée. Journal complet : $BUILD_LOG" >&2
  trap - EXIT
  exit 1
fi

grep -E "warning:" "$BUILD_LOG" | grep -v SourcePackages | sort -u || true

APP_DIR="$(xcodebuild -scheme "$SCHEME" -configuration "$CONFIGURATION" -destination 'platform=macOS' \
           -showBuildSettings 2>/dev/null | awk -F' = ' '/ BUILT_PRODUCTS_DIR/ {print $2; exit}')"
APP="$APP_DIR/$SCHEME.app"

if [[ ! -d "$APP" ]]; then
  echo "!! Bundle introuvable : $APP" >&2
  exit 1
fi

if [[ $LAUNCH -eq 0 ]]; then
  echo "==> Prêt : $APP"
  exit 0
fi

# Sans ça, `open` se contente de ramener l'ancienne version au premier plan.
if pgrep -f "$APP/Contents/MacOS/$SCHEME" >/dev/null 2>&1; then
  echo "==> Arrêt de l'instance en cours"
  osascript -e "tell application id \"$BUNDLE_ID\" to quit" >/dev/null 2>&1 || true
  for _ in $(seq 1 20); do
    pgrep -f "$APP/Contents/MacOS/$SCHEME" >/dev/null 2>&1 || break
    sleep 0.25
  done
  pkill -f "$APP/Contents/MacOS/$SCHEME" >/dev/null 2>&1 || true
fi

echo "==> Lancement : $APP"
open "$APP"

if [[ $FOLLOW_LOGS -eq 1 ]]; then
  echo "==> Journal (Ctrl+C pour sortir)"
  log stream --style compact --predicate "subsystem == \"$BUNDLE_ID\""
fi
