#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
umask 077
app="$PWD/.work/PagerMic.app"
mkdir -p "$app/Contents/MacOS"
# Keep a signed, unchanged build intact. Re-signing can invalidate a previous grant.
if [[ -x "$app/Contents/MacOS/PagerMic" && "$app/Contents/MacOS/PagerMic" -nt voice/Mic.swift && "$app/Contents/MacOS/PagerMic" -nt voice/build-mic.sh ]] &&
   cmp -s voice/Info.plist "$app/Contents/Info.plist" &&
   codesign --verify --strict "$app" 2>/dev/null; then
  echo "$app"
  exit 0
fi
plutil -lint voice/Info.plist >/dev/null
ent="$(mktemp "$PWD/.work/mic-entitlements.XXXXXXXX")"
trap 'rm -f "$ent"' EXIT
cat >"$ent" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>com.apple.security.device.audio-input</key><true/>
</dict></plist>
PLIST
cp voice/Info.plist "$app/Contents/Info.plist"
xcrun swiftc -swift-version 5 -target "$(uname -m)-apple-macosx13.0" -O voice/Mic.swift -o "$app/Contents/MacOS/PagerMic"
codesign --force --sign - --timestamp=none --options runtime --entitlements "$ent" "$app"
codesign --verify --strict "$app"
echo "$app"
