#!/bin/sh
# Usage: tests/run_tests.sh   (run from anywhere)
# Each case dir has trace.txt plus any of:
#   expected.txt   statistics.txt the decoder must produce
#   explain.txt    full stdout of `decoder --explain` (minus the final summary line)
#   mnemonics.txt  just the header lines (starting "0x") of `decoder --explain`
# A case with an XFAIL file is a known decoder bug: expected to differ until fixed.
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/mipstest.XXXXXX")
gcc -std=c99 -Wall -Wextra -o "$work/decoder" "$root/decoder.c" || exit 1
fail=0

# check <case> <label> <expected-file> <actual-file>
check() {
  if diff -q "$3" "$4" >/dev/null; then
    if [ -f "$root/tests/cases/$1/XFAIL" ]; then echo "XPASS $1 $2 (remove XFAIL)"; else echo "PASS  $1 $2"; fi
  else
    if [ -f "$root/tests/cases/$1/XFAIL" ]; then echo "XFAIL $1 $2 (known bug)"
    else echo "FAIL  $1 $2"; diff "$3" "$4" | head -20; fail=1; fi
  fi
}

for dir in "$root"/tests/cases/*/; do
  name=$(basename "$dir")
  mkdir "$work/$name" && cp "$dir/trace.txt" "$work/$name/"
  (cd "$work/$name" && "$work/decoder" --explain > explain_out.txt)
  grep -v '^Decoded ' "$work/$name/explain_out.txt" > "$work/$name/explain_body.txt"
  grep '^0x' "$work/$name/explain_out.txt" > "$work/$name/mnemonics_out.txt"
  [ -f "$dir/expected.txt" ]  && check "$name" stats    "$dir/expected.txt"  "$work/$name/statistics.txt"
  [ -f "$dir/explain.txt" ]   && check "$name" explain  "$dir/explain.txt"   "$work/$name/explain_body.txt"
  [ -f "$dir/mnemonics.txt" ] && check "$name" mnemonic "$dir/mnemonics.txt" "$work/$name/mnemonics_out.txt"
done

# ---- --decode command-line mode ----
cli="$root/tests/cli"
dec="$work/decoder"

"$dec" --decode --pc 0x8 0x00431020 > "$work/d1.txt"
check cli "decode single word" "$cli/decode_add.txt" "$work/d1.txt"

"$dec" --decode --pc 0x00400000 14600001 0x0800001C 3C081001 | grep '^0x' > "$work/d2.txt"
check cli "decode multiple words" "$cli/decode_multi_headers.txt" "$work/d2.txt"

# expect_fail <label> <args...>: must exit 2 and print nothing on stdout
expect_fail() {
  label=$1; shift
  out=$("$dec" "$@" 2>/dev/null); rc=$?
  if [ "$rc" -eq 2 ] && [ -z "$out" ]; then echo "PASS  cli $label"; else echo "FAIL  cli $label (rc=$rc)"; fail=1; fi
}
expect_fail "no words"          --decode
expect_fail "non-hex word"      --decode xyz
expect_fail "word over 32 bits" --decode 0x1FFFFFFFF
expect_fail "--pc without value" --decode --pc
expect_fail "--pc without --decode" --pc 4
expect_fail "unknown option"    --bogus

rm -rf "$work"
exit $fail
