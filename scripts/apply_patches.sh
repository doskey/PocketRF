#!/bin/sh
# Apply CardputerZero patches to the pinned upstream Flipper firmware checkout.
# Idempotent: finds how many of the patches (in order) the checkout already
# has, by comparing its files with upstream plus the first k patches, and
# applies the rest. Later patches may change lines of earlier ones, so a
# single patch cannot be checked on its own.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT/upstream"
GIT_DIR_UP=$(git rev-parse --absolute-git-dir)
TMP_INDEX="$GIT_DIR_UP/pocketrf-index.$$"
trap 'rm -f "$TMP_INDEX" "$TMP_INDEX.wt"' EXIT

PATCHES=$(ls "$ROOT"/patches/*.patch)

# Tree of the working files (tracked files and new, not ignored ones).
cp "$GIT_DIR_UP/index" "$TMP_INDEX.wt" 2>/dev/null || true
GIT_INDEX_FILE="$TMP_INDEX.wt" git add -A .
WORK_TREE=$(GIT_INDEX_FILE="$TMP_INDEX.wt" git write-tree)

# Tree after the first k patches, for k = 0..N.
GIT_INDEX_FILE="$TMP_INDEX" git read-tree HEAD
TREE=$(GIT_INDEX_FILE="$TMP_INDEX" git write-tree)
DONE=0
[ "$TREE" = "$WORK_TREE" ] && DONE=0 && FOUND=1 || FOUND=0
K=0
for p in $PATCHES; do
    K=$((K + 1))
    GIT_INDEX_FILE="$TMP_INDEX" git apply --cached "$p"
    TREE=$(GIT_INDEX_FILE="$TMP_INDEX" git write-tree)
    if [ "$TREE" = "$WORK_TREE" ]; then
        DONE=$K
        FOUND=1
    fi
done

if [ "$FOUND" != 1 ]; then
    echo "upstream has changes that are not the patches in patches/ (or older versions of them)." >&2
    echo "Reset it (git -C upstream checkout -- . && git -C upstream clean -fd) and configure again." >&2
    exit 1
fi

K=0
for p in $PATCHES; do
    K=$((K + 1))
    if [ "$K" -le "$DONE" ]; then
        echo "already applied: $(basename "$p")"
    else
        git apply "$p"
        echo "applied: $(basename "$p")"
    fi
done
