#!/usr/bin/env bash
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
MODULE="$DIR/module"
OUT="$DIR/out"

ZIP="$OUT/retune432-v1.0.0.zip"
rm -f "$ZIP"
cd "$MODULE"
zip -r9 "$ZIP" . -x '*.DS_Store'
echo "Packed: $ZIP ($(du -h "$ZIP" | cut -f1))"
