#!/usr/bin/env bash
# random.sh RHEA DIR FROM TO: random programs have to print the same whether gcc or rhea compiles them.
# Those that do not stay in DIR.
export RHEA=$1 DIR=$2 SRC=$(dirname "$0"); mkdir -p "$DIR"; rm -f "$DIR"/*.c
one() {
  d=$DIR/$1; perl "$SRC/random.pl" "$1" > "$d.c"
  # -frounding-math: without it gcc makes -0 of 0 - (double)i for i = 0
  gcc -w -O0 -frounding-math -fwrapv -ffp-contract=off -fno-strict-aliasing "$d.c" -o "$d.gcc" || { echo "$1: gcc refuses it"; return; }
  "$RHEA" -w "$d.c" -o "$d.rhea" || { echo "$1: rhea refuses it"; return; }
  a=$(timeout 10 "$d.gcc" 2>&1; echo $?) 2> /dev/null; b=$(timeout 10 "$d.rhea" 2>&1; echo $?) 2> /dev/null
  if [ "$a" = "$b" ]; then rm -f "$d".*; else echo "$1: different"; fi
}
export -f one
bad=$(seq "$3" "$4" | xargs -P "${JOBS:-8}" -I{} bash -c 'one {}' 2>&1)
[ -z "$bad" ] || { echo "$bad" | sort -n; echo "see $DIR"; exit 1; }
echo "$(($4 - $3 + 1)) programs agree"
