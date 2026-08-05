#!/usr/bin/env bash
#
# Archive, signe en Developer ID, notarise et agrafe Termix.
#
# Prérequis :
#   - un certificat « Developer ID Application » dans le trousseau ;
#   - un profil de notarisation enregistré une fois pour toutes :
#       xcrun notarytool store-credentials termix \
#         --apple-id <votre-identifiant> --team-id <TEAM_ID> --password <mot-de-passe-app>
#
# Usage :
#   DEVELOPMENT_TEAM=XXXXXXXXXX ./scripts/notarize.sh
#
# Aucun secret n'est lu ni écrit par ce script : notarytool va les chercher dans le trousseau.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DIST="$ROOT/dist"
ARCHIVE="$DIST/Termix.xcarchive"
APP="$DIST/Termix.app"
ZIP="$DIST/Termix.zip"

: "${DEVELOPMENT_TEAM:?DEVELOPMENT_TEAM doit être défini (identifiant d'équipe Apple)}"
NOTARY_PROFILE="${NOTARY_PROFILE:-termix}"

rm -rf "$DIST"
mkdir -p "$DIST"

echo "==> Archivage"
xcodebuild archive \
  -project "$ROOT/Termix.xcodeproj" \
  -scheme Termix \
  -configuration Release \
  -destination 'generic/platform=macOS' \
  -archivePath "$ARCHIVE" \
  DEVELOPMENT_TEAM="$DEVELOPMENT_TEAM" \
  CODE_SIGN_STYLE=Manual \
  CODE_SIGN_IDENTITY="Developer ID Application"

echo "==> Export"
cat > "$DIST/ExportOptions.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>method</key>
	<string>developer-id</string>
	<key>teamID</key>
	<string>$DEVELOPMENT_TEAM</string>
	<key>signingStyle</key>
	<string>manual</string>
</dict>
</plist>
PLIST

xcodebuild -exportArchive \
  -archivePath "$ARCHIVE" \
  -exportPath "$DIST" \
  -exportOptionsPlist "$DIST/ExportOptions.plist"

echo "==> Vérification : sandbox absent, hardened runtime présent"
codesign -d --entitlements - --xml "$APP" \
  | plutil -convert xml1 -o - - \
  | grep -q 'com.apple.security.app-sandbox' \
  && echo "   entitlement app-sandbox déclaré (doit être <false/>)"
codesign -d -v "$APP" 2>&1 | grep -q 'flags=.*runtime' \
  || { echo "!! hardened runtime absent, la notarisation échouerait" >&2; exit 1; }

echo "==> Notarisation"
ditto -c -k --keepParent "$APP" "$ZIP"
xcrun notarytool submit "$ZIP" --keychain-profile "$NOTARY_PROFILE" --wait

echo "==> Agrafage"
xcrun stapler staple "$APP"
xcrun stapler validate "$APP"

rm -f "$ZIP"
ditto -c -k --keepParent "$APP" "$ZIP"
echo "==> Prêt : $ZIP"
