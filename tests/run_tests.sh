#!/bin/sh
# Usage: tests/run_tests.sh   (run from anywhere)
# Each case dir has trace.txt and expected.txt. A case with an XFAIL file is a
# known decoder bug: it is expected to differ until the bug is fixed.
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/mipstest.XXXXXX")
gcc -std=c99 -Wall -Wextra -o "$work/decoder" "$root/decoder.c" || exit 1
fail=0
for dir in "$root"/tests/cases/*/; do
  name=$(basename "$dir")
  mkdir "$work/$name" && cp "$dir/trace.txt" "$work/$name/"
  (cd "$work/$name" && "$work/decoder")
  if diff -q "$dir/expected.txt" "$work/$name/statistics.txt" >/dev/null; then
    if [ -f "$dir/XFAIL" ]; then echo "XPASS $name (remove XFAIL)"; else echo "PASS  $name"; fi
  else
    if [ -f "$dir/XFAIL" ]; then echo "XFAIL $name (known bug)"; else echo "FAIL  $name"; diff "$dir/expected.txt" "$work/$name/statistics.txt" | head -20; fail=1; fi
  fi
done
rm -rf "$work"
exit $fail
