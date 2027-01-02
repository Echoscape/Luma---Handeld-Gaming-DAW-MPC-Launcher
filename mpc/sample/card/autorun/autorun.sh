#!/bin/sh
# Starts Luma 8 from the microSD card of an MPC Sample.
# SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
# The order of the steps follows MAGPIE's launcher (MIT, Copyright (c) 2026 thoughtgrain and MAGPIE contributors).
#
# Akai's software runs this while it may still be starting, so this script only queues Luma as a unit of its own and
# returns. That unit waits until Akai's software (ac50.service) is up, stops it, runs Luma, and starts it again however
# Luma ends. Under SampleBoot Akai's software is already stopped, so Luma starts at once.
#
# The card does not allow programs to run from it, so Luma is copied to /run, which is memory. Nothing is ever written to
# the MPC's own storage: songs, samples and luma.log stay on the card.
set -u
export PATH="${PATH:-/usr/sbin:/usr/bin:/sbin:/bin}"
HERE=$(cd "$(dirname -- "$0")" && pwd)
RAM=${LUMA_RAM:-/run/luma8}
LOG=$HERE/luma.log
SVC=ac50.service
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$LOG" 2>/dev/null; }

# The top of the card: the longest mount point this folder is in. /proc/mounts writes a space as \040.
CARD=; best=1
while read -r _dev point _rest; do
  point=$(printf '%b' "$point")
  case "$HERE/" in "$point"/*) if [ ${#point} -gt $best ]; then CARD=$point; best=${#point}; fi ;; esac
done < "${LUMA_MOUNTS:-/proc/mounts}"

mkdir -p "$RAM" || exit 1
[ -f "$LOG" ] && tail -n 300 "$LOG" > "$RAM/log" 2>/dev/null && cp "$RAM/log" "$LOG" 2>/dev/null
say "start ($*) from $HERE, card ${CARD:-not found}, Akai's software: $(systemctl is-active $SVC 2>&1)"
if systemctl is-active --quiet luma8.service; then say "already running"; exit 0; fi
[ -n "$CARD" ] || { say "not on a card: nothing started"; exit 1; }
rm -f "$RAM/off"
cp "$HERE/luma" "$RAM/luma" && chmod 755 "$RAM/luma" || { say "could not copy Luma to memory"; exit 1; }

# Brings Akai's software back. Also run by systemd after Luma, in case run.sh itself was killed.
cat > "$RAM/back.sh" <<'RUN'
#!/bin/sh
RAM=$1
[ -f "$RAM/off" ] && exit 0
systemctl reset-failed ac50.service 2>/dev/null
systemctl start --no-block ac50.service
RUN

cat > "$RAM/run.sh" <<'RUN'
#!/bin/sh
RAM=$1; HERE=$2; CARD=$3; WAIT=$4; SVC=ac50.service; CHILD=
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$HERE/luma.log" 2>/dev/null; }
if [ "$WAIT" = wait ]; then
  n=0; while [ $n -lt 45 ] && ! systemctl is-active --quiet $SVC; do n=$((n + 1)); sleep 1; done
  say "Akai's software: $(systemctl is-active $SVC 2>&1) after $n s"
fi
back() {
  trap '' EXIT TERM INT HUP
  if [ -n "$CHILD" ] && kill -0 "$CHILD" 2>/dev/null; then kill "$CHILD"; wait "$CHILD"; fi
  say "starting Akai's software"; sync; /bin/sh "$RAM/back.sh" "$RAM"; rm -f "$RAM/luma"; exit 0
}
trap back EXIT TERM INT HUP
systemctl stop $SVC
if systemctl is-active --quiet $SVC; then say "Akai's software did not stop"; exit 1; fi
"$RAM/luma" --run "$CARD" 2>> "$HERE/luma.log" &
CHILD=$!
wait "$CHILD"; code=$?; CHILD=
say "Luma closed ($code)"
if [ $code = 42 ]; then                 # POWER: the song is saved, switch the unit off
  : > "$RAM/off"; trap - EXIT TERM INT HUP; sync; systemctl --no-block poweroff && exit 0
  rm -f "$RAM/off"; back
fi
RUN

state=$(systemctl is-active $SVC 2>/dev/null)
if [ "${1:-}" = --from-stock ] || [ "$state" = active ] || [ "$state" = activating ]; then
  # without the extra safety line if this systemd does not take it: run.sh brings Akai's software back as well
  systemd-run --unit=luma8 --collect --no-block --property="ExecStopPost=/bin/sh $RAM/back.sh $RAM" /bin/sh "$RAM/run.sh" "$RAM" "$HERE" "$CARD" wait >> "$LOG" 2>&1 ||
  systemd-run --unit=luma8 --collect --no-block /bin/sh "$RAM/run.sh" "$RAM" "$HERE" "$CARD" wait >> "$LOG" 2>&1 || { say "could not start"; exit 1; }
  exit 0
fi
exec /bin/sh "$RAM/run.sh" "$RAM" "$HERE" "$CARD" now
