#!/bin/sh
# seed-k2test.sh — retry seeding ONLY k2-test store, using a trigger that actually
# runs >=1 test so the k2-test.init.* staging dir appears (same seed_one mechanism
# as seed-store.sh; trigger changed from `-k __seed_no_match__` which picks 0 tests).
set -e
PKGDIR="$1"
BASE="$(cd "$PKGDIR/.." && pwd)"
PATH="$BASE/.blood/bin:$HOME/.blood/bin:$PATH"
export XDG_CACHE_HOME="$BASE/tmp/cache"
WSNAME=$(basename "$PKGDIR")
F52=""
seed_one() {
  STORE="$1"; TRIGGER="$2"
  cd "$PKGDIR"
  sh -c "$TRIGGER" >/dev/null 2>&1 || true
  sleep 0.2
  if [ -z "$F52" ]; then
    F52=$(ls -d "$XDG_CACHE_HOME"/blood/v1/ws/*/f52 2>/dev/null | while read d; do
      [ -f "$(dirname "$d")/origin" ] && grep -q "$WSNAME" "$(dirname "$d")/origin" 2>/dev/null && echo "$d"
    done | tail -1)
    [ -n "$F52" ] || F52=$(ls -dt "$XDG_CACHE_HOME"/blood/v1/ws/*/f52 2>/dev/null | head -1)
  fi
  [ -n "$F52" ] || { echo "ERROR: no f52 dir"; exit 1; }
  rm -rf "$F52/$STORE"
  SNAP="$BASE/tmp/stage-snap-$STORE"
  rm -rf "$SNAP"; mkdir -p "$SNAP"
  perl -e '
  my ($f52, $store, $out) = @ARGV;
  my $deadline = time + 20; my $n = 0;
  while (time < $deadline && $n < 500) {
    opendir(my $d, $f52) or die $!;
    my @ents = grep { /^\Q$store\E\.init\./ && -d "$f52/$_" } readdir($d);
    closedir $d;
    for my $e (@ents) {
      my $dst = sprintf("%s/%03d", $out, $n);
      if (system("cp", "-a", "$f52/$e", $dst) == 0) { $n++ }
    }
    select(undef, undef, undef, 0.001);
  }
  print "snapshots($store): $n\n";
  ' "$F52" "$STORE" "$SNAP" &
  CPID=$!
  sleep 0.2
  cd "$PKGDIR" && sh -c "$TRIGGER" >/dev/null 2>&1 || true
  wait $CPID
  LAST=""
  for cand in $(ls -d "$SNAP"/* 2>/dev/null | sort -r); do
    if [ -f "$cand/stage/journal" ]; then LAST="$cand"; break; fi
  done
  [ -n "$LAST" ] || { echo "WARN: no snapshot for $STORE (ถ้า trigger ไม่เคย init ก็ปกติ ข้าม)"; return 0; }
  echo "assembling $STORE from: $LAST"
  mkdir -p "$F52/$STORE"
  cp -a "$LAST/stage/." "$F52/$STORE/"
  if [ ! -f "$F52/$STORE/HEAD" ]; then
    for t in "$F52/$STORE"/.HEAD.blood-tmp-*; do [ -f "$t" ] && mv "$t" "$F52/$STORE/HEAD"; done
  fi
}
seed_one k2-test "blood test -k is_thai"
