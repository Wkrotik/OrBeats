#!/bin/bash
# The hand-over of an update to the PS4's installer, with a stand-in for the installer. It cannot prove what a real PS4 answers.
set -e
cd "$(dirname "$0")/.."
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
mkdir -p "$work/data/pkg"; echo package > "$work/data/pkg/OrBeats-9.9.9.pkg"
check() {  # <installer> <text that must appear>...
  local said; said=$(ORB_INSTALLER=$1 timeout 30 ./build/run_ps4_program build/ps4/install_package.elf "$work" 2>&1 || true); shift
  for text in "$@"; do grep -qF -- "$text" <<< "$said" || { echo "missing: $text"; echo "$said"; exit 1; }; done
  if grep -qE "no stand-in|signal|gave them back" <<< "$said"; then echo "$said"; exit 1; fi
}
check "" "[installer] /user/data/pkg/OrBeats-9.9.9.pkg, OrBeats Manager 9.9.9, kind 5, option 0x10000, slot 0" "installer: copied 7232 KB" "result taken"
check old "take the package: 0x80990088" "find the old task: 0x00000000" "let go of it: 0x00000000" "result taken"
check stubborn "result refused: It does not replace an app that is open."
check broken "trouble: 0x80a30026" "result refused: There is not enough free space."
rm "$work/data/pkg/OrBeats-9.9.9.pkg"
check "" "result refused: Its installer says 0x80990033."
echo "installer: 5 cases passed"
