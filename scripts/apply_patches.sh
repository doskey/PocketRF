#!/bin/sh
# Apply CardputerZero patches to the pinned upstream Flipper firmware checkout.
# Idempotent: patches that are already applied are skipped.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT/upstream"
for p in "$ROOT"/patches/*.patch; do
    if git apply --reverse --check "$p" 2>/dev/null; then
        echo "already applied: $(basename "$p")"
    else
        git apply "$p"
        echo "applied: $(basename "$p")"
    fi
done
