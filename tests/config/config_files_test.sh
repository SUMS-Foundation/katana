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

#every other error stops katana too
bad()
{
  printf "$1" > extra
  HOME="$work/home" "$katana" -c extra script.ksh > out 2>&1 && fail "accepted: $1"
  grep -q -a "^extra:$2" out || fail "message for: $1"
}
bad '{\n\n maxWaitForPatching: 0\n}' '3: maxWaitForPatching must be an integer from 1 to 86400'
bad '{maxWaitForPatching: 86401}' '1: maxWaitForPatching must be'
bad '{maxWaitForPatching: 5x}' '1: maxWaitForPatching must be'
bad '{maxWaitForPatching: -3}' '1: maxWaitForPatching must be'
bad '{flags: {checkPtraceWrites: yes}}' '1: checkPtraceWrites must be true or false'
bad '{flags: true}' '1: flags must be an object'
bad '{flags: {a: {b: 1}}}' '1: objects nested too deeply'
bad '{maxWaitForPatching: 5' "1: expected '}'"
bad '{maxWaitForPatching 5}' "1: expected ':'"
bad '{a: 1 b: 2}' "1: expected ',' or '}'"
bad '{a: "open\n}' '1: unterminated string'
bad '{} {}' "1: unexpected text after the closing '}'"
bad 'maxWaitForPatching: 5' "1: expected '{'"
bad '{,}' '1: expected a name or a value'
bad '{a: 1}\000' '1: file contains a NUL byte'
exit 0
