#!/bin/sh
#Checks that the shell handles variables and strings, and that a command
#given something it cannot use stops the script with a message

katana="$(cd "$(dirname "$0")/../.." && pwd)/src/katana"
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
cd "$work" || exit 1

fail()
{
  echo "shell test failed: $1"
  cat out
  exit 1
}

#run SCRIPT: runs katana on the script, output goes to out
run()
{
  printf '%b\n' "$1" > script.ksh
  "$katana" script.ksh > out 2>&1
}

#refused SCRIPT MESSAGE: katana must stop with exactly this message
refused()
{
  run "$1"
  [ $? -eq 1 ] || fail "no failure status from: $1"
  grep -q "error message is '$2'" out || fail "no message '$2' from: $1"
}

echo data > raw
run '$a = !echo one\n$a = !echo two\nhash elf $a' || fail "assigning a string twice"
run 'hash elf ""' || fail "empty string"
run '$r = load "raw"\nsave $r "copy"' || fail "raw data"
cmp -s raw copy || fail "raw data changed"

refused '$e = load "missing"' 'Unable to open file missing for reading'
refused '$r = load "raw"\nsave $r "missing/copy"' 'Unable to open file missing/copy for writing'
refused '$e = load "/bin/true"\nsave $e $e' 'Second parameter to save command must be a filename or variable representing a filename'
refused '$e = load "/bin/true"\n$r = load $e' 'Load command requires a filename'
refused '$r = load "raw"\ninfo eh $r' 'Cannot write info out because first parameter was not an ELF object'
refused '$r = load "raw"\ninfo patch $r' 'Cannot write info out because first parameter was not an ELF object'
refused '$h = hash elf "a"' 'The result of hash cannot be assigned to a variable, integer variables are not supported yet'

"$katana" -l missing > out 2>&1 && fail "listing a missing file"
grep -q "Cannot open missing" out || fail "no message for a missing file"
exit 0
