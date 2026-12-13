#!/usr/bin/env bash
# Copies the publishable part of this (private) repository into the public repository's working copy.
#   sh tools/export_public.sh <path to the public repo checkout>
# Left out: CLAUDE.md (private working notes), docs/*.pdf (manual scans), the Steam Deck deploy script
# (private host setup), everything .gitignore keeps out (game data, builds, Ghidra projects and output).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; DST="$1"
mkdir -p "$DST"
cd "$ROOT"
git ls-files | grep -v -E '^(CLAUDE\.md|public/.*|docs/.*\.pdf|port/tools/deploy-deck\.sh)$' | while read -r f; do
  mkdir -p "$DST/$(dirname "$f")"; cp "$f" "$DST/$f"
done
cp public/README.md public/LICENSE public/THIRD-PARTY.md "$DST/"; cp public/gitignore "$DST/.gitignore"
mkdir -p "$DST/assets/screenshots"; cp public/assets/icon.png "$DST/assets/"; cp public/assets/screenshots/*.png "$DST/assets/screenshots/"
echo "exported $(git ls-files | wc -l) tracked files (minus private ones) to $DST"
