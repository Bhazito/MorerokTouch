#!/bin/sh
# Brings upstream (morerokk/MHGURecomp) into this fork: its newest release tag, or the one given.
set -e
cd "$(dirname "$0")/.."
git remote get-url upstream >/dev/null 2>&1 || git remote add upstream https://github.com/morerokk/MHGURecomp.git
git fetch upstream --tags
if [ -n "$1" ]; then target="$1"
else target=$(git tag --list 'v[0-9]*' --sort=-v:refname | while read -r t; do git merge-base --is-ancestor "$t" upstream/master 2>/dev/null && { echo "$t"; break; }; done)
fi
[ -n "$target" ] || { echo "no upstream tag found; give one: $0 <tag|upstream/master>"; exit 1; }
echo "merging $target"
if git merge --no-edit "$target"; then echo "merged"; else
    echo "Conflicts. Only the files listed in docs/FORK.md should conflict: keep both sides, git add, git commit."
    git diff --name-only --diff-filter=U
    exit 1
fi
tools/check-hooks.sh
echo "now: make test-touch"
