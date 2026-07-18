#!/bin/bash
# Shared headless-QEMU test harness for MinimalOS.
#
# Boots os.img headlessly, exposes a QEMU monitor over a unix socket for
# screendump/sendkey, and (once the kernel has a serial driver) logs COM1 to
# a file so boot/test progress can be polled without racing screenshot timing.
#
# Usage:
#   scripts/qemu-test.sh start [image]   # boot, print PID/socket/serial paths
#   scripts/qemu-test.sh screenshot <out.png>
#   scripts/qemu-test.sh keys <key> [key...]   # QEMU 'sendkey' names, space separated
#   scripts/qemu-test.sh wait-for <string> [timeout_seconds]  # poll serial.log
#   scripts/qemu-test.sh mouse <dx> <dy> [buttons]   # relative move, optional button mask (1=left,2=right,4=middle; 0 releases)
#   scripts/qemu-test.sh stop

set -euo pipefail

RUN_DIR="/tmp/minimalos-qemu-test"
MONITOR_SOCK="$RUN_DIR/monitor.sock"
SERIAL_LOG="$RUN_DIR/serial.log"
PID_FILE="$RUN_DIR/qemu.pid"
IMAGE_DEFAULT="os.img"

mon() {
    # Send one monitor command, discard the interactive echo/prompt noise.
    printf "%s\n" "$1" | nc -U "$MONITOR_SOCK" -w 2 > /dev/null
}

cmd_start() {
    local image="${1:-$IMAGE_DEFAULT}"
    mkdir -p "$RUN_DIR"
    rm -f "$MONITOR_SOCK" "$SERIAL_LOG" "$PID_FILE"

    qemu-system-i386 -m 1G -drive file="$image",format=raw \
        -display none \
        -monitor "unix:$MONITOR_SOCK,server,nowait" \
        -serial "file:$SERIAL_LOG" \
        > "$RUN_DIR/qemu.log" 2>&1 &
    local pid=$!
    echo "$pid" > "$PID_FILE"
    disown

    # Wait for the monitor socket to come up before returning.
    for _ in $(seq 1 50); do
        [ -S "$MONITOR_SOCK" ] && break
        sleep 0.1
    done
    if [ ! -S "$MONITOR_SOCK" ]; then
        echo "ERROR: monitor socket never appeared, see $RUN_DIR/qemu.log" >&2
        exit 1
    fi

    echo "started: pid=$pid monitor=$MONITOR_SOCK serial=$SERIAL_LOG"
}

cmd_screenshot() {
    local out="${1:?usage: qemu-test.sh screenshot <out.png>}"
    local ppm="$RUN_DIR/shot.ppm"
    mon "screendump $ppm"
    sleep 0.3
    sips -s format png "$ppm" --out "$out" > /dev/null
    echo "$out"
}

cmd_keys() {
    for k in "$@"; do
        mon "sendkey $k"
        sleep 0.03
    done
}

cmd_wait_for() {
    local needle="${1:?usage: qemu-test.sh wait-for <string> [timeout_seconds]}"
    local timeout="${2:-20}"
    local elapsed=0
    while [ "$elapsed" -lt "$timeout" ]; do
        if [ -f "$SERIAL_LOG" ] && grep -q -- "$needle" "$SERIAL_LOG" 2>/dev/null; then
            echo "found: $needle"
            return 0
        fi
        sleep 0.5
        elapsed=$((elapsed + 1))
    done
    echo "TIMEOUT waiting for: $needle" >&2
    return 1
}

cmd_mouse() {
    # Wraps QEMU's HMP mouse_move/mouse_button so PS/2 mouse verification
    # stays screenshot-driven and scriptable, matching every other test in
    # this harness. mouse_move sends relative deltas (no absolute pointing
    # device like usb-tablet is attached), which QEMU's emulated i8042
    # controller turns into standard PS/2 packets, the same path a real
    # mouse's IRQ12 packets would take.
    local dx="${1:?usage: qemu-test.sh mouse <dx> <dy> [buttons]}"
    local dy="${2:?usage: qemu-test.sh mouse <dx> <dy> [buttons]}"
    local buttons="${3:-}"
    mon "mouse_move $dx $dy"
    if [ -n "$buttons" ]; then
        sleep 0.05
        mon "mouse_button $buttons"
    fi
}

cmd_stop() {
    if [ -S "$MONITOR_SOCK" ]; then
        mon "quit" || true
        sleep 0.5
    fi
    if [ -f "$PID_FILE" ]; then
        pid="$(cat "$PID_FILE")"
        kill "$pid" 2>/dev/null || true
    fi
    pkill -f "qemu-system-i386.*$RUN_DIR" 2>/dev/null || true
    rm -f "$MONITOR_SOCK" "$PID_FILE"
    echo "stopped"
}

case "${1:-}" in
    start)      shift; cmd_start "$@" ;;
    screenshot) shift; cmd_screenshot "$@" ;;
    keys)       shift; cmd_keys "$@" ;;
    wait-for)   shift; cmd_wait_for "$@" ;;
    mouse)      shift; cmd_mouse "$@" ;;
    stop)       shift; cmd_stop "$@" ;;
    *)
        echo "usage: $0 {start [image]|screenshot <out.png>|keys <key...>|wait-for <string> [timeout]|mouse <dx> <dy> [buttons]|stop}" >&2
        exit 1
        ;;
esac
