#!/bin/zsh
set -euo pipefail

SCRIPT_DIR=${0:A:h}
TOOL="$SCRIPT_DIR/.build/display-audio-fix"

make -s -C "$SCRIPT_DIR"

usage() {
    print -u2 "Usage:"
    print -u2 "  $0 list"
    print -u2 "  $0 on DISPLAY_UID"
    print -u2 "  $0 status"
    print -u2 "  $0 off DISPLAY_UID"
    print -u2 "  $0 built-in"
    print -u2 "  $0 remove"
}

case ${1:-} in
    list)
        [[ $# -eq 1 ]] || { usage; exit 2; }
        "$TOOL" list
        ;;
    on)
        [[ $# -eq 2 ]] || { usage; exit 2; }
        "$TOOL" create "$2"
        "$TOOL" status
        "$TOOL" activate
        ;;
    status)
        [[ $# -eq 1 ]] || { usage; exit 2; }
        "$TOOL" status
        ;;
    off)
        [[ $# -eq 2 ]] || { usage; exit 2; }
        "$TOOL" select "$2"
        ;;
    built-in)
        [[ $# -eq 1 ]] || { usage; exit 2; }
        "$TOOL" select BuiltInSpeakerDevice
        ;;
    remove)
        [[ $# -eq 1 ]] || { usage; exit 2; }
        "$TOOL" select BuiltInSpeakerDevice
        "$TOOL" destroy
        ;;
    *)
        usage
        exit 2
        ;;
esac
