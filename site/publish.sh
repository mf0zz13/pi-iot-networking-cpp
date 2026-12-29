#!/usr/bin/env bash
# Lead only. A dry run creates the same commit, but updates no branch.
set -euo pipefail
case "$#:${1-}" in
    0:) dry=no ;;
    1:--dry-run) dry=yes ;;
    *) echo 'Usage: site/publish.sh [--dry-run]' >&2; exit 2 ;;
esac
cd "$(dirname "$0")/.."
repo=https://github.com/mf0zz13/pi-iot-networking-cpp.git
fail() { printf '%s\n' "$*" >&2; exit 1; }
source_sha=$(git rev-parse HEAD)
check_main() {
    [[ $(git symbolic-ref -q HEAD) == refs/heads/main ]] || fail 'Check out main first.'
    local changes remote
    changes=$(git status --porcelain --untracked-files=all)
    [[ -z $changes ]] || fail 'main is not clean.'
    remote=$(git ls-remote --exit-code "$repo" refs/heads/main)
    [[ ${remote%%[[:space:]]*} == "$source_sha" && $(git rev-parse HEAD) == "$source_sha" ]] ||
        fail 'main must equal GitHub main.'
}
check_main
# Build only tracked files. In particular, never ship an ignored local code file.
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
git archive "$source_sha" site content code qa/summary.json qa/gates | tar -x -C "$tmp"
python3 "$tmp/site/build.py"
# Use a private index: gh-pages can already be checked out in another worktree.
remote=$(git ls-remote --exit-code "$repo" refs/heads/gh-pages)
parent=${remote%%[[:space:]]*}
git fetch --no-tags --no-write-fetch-head "$repo" "$parent"
tree=$(
    export GIT_INDEX_FILE="$tmp/index" GIT_DIR="$(git rev-parse --absolute-git-dir)"
    cd "$tmp/site/dist"
    export GIT_WORK_TREE="$PWD"
    git read-tree --empty
    git add --all -- .
    git write-tree
)
commit=$(git commit-tree "$tree" -p "$parent" -m "Site built from main $source_sha")
git show --stat --oneline "$commit"
check_main
if [[ $dry == yes ]]; then
    printf 'Dry run: %s would follow %s on gh-pages (not pushed).\n' "$commit" "$parent"
else
    git push "$repo" "$commit:refs/heads/gh-pages"
fi
