#!/bin/sh
#Checks which configuration files katana reads, in which order, and
#that a bad file stops katana with the file name and line

katana="$(cd "$(dirname "$0")/../.." && pwd)/src/katana"
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/home/.config" "$work/cwd"
cd "$work/cwd" || exit 1
printf '#!/usr/bin/env katana\n$e=load "/bin/true"\n' > script.ksh

fail()
{
  echo "configuration file test failed: $1"
  exit 1
}

#no files: nothing about configuration is printed
HOME="$work/home" "$katana" script.ksh > out 2>&1 || fail "run without files"
grep -q -i configuration out && fail "output mentions configuration without files"

#each file carries an unknown property, so katana warns once per file read
echo '{home: 1}' > "$work/home/.katana"
echo '{xdg: 1}' > "$work/home/.config/katana"
echo '{cwd: 1}' > .katana
echo '{cmdline: 1}' > extra
HOME="$work/home" "$katana" -c extra script.ksh > out 2>&1 || fail "run with files"
order=$(sed -n 's/.*unknown configuration property \([a-z]*\) ignored/\1/p' out | tr '\n' ' ')
[ "$order" = "home xdg cwd cmdline " ] || fail "files read in order '$order'"

#a bad file stops katana with its name and line
printf '{\n maxWaitForPatching: 0\n}\n' > .katana
HOME="$work/home" "$katana" script.ksh > out 2>&1 && fail "bad ./.katana accepted"
grep -q '^\.katana:2: maxWaitForPatching must be' out || fail "bad ./.katana message"

#-c with a missing file stops katana
rm .katana
HOME="$work/home" "$katana" -c missing script.ksh > out 2>&1 && fail "missing -c file accepted"
grep -q 'Unable to load configuration file missing' out || fail "missing -c file message"
exit 0
