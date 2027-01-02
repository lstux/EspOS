#!/usr/bin/env bash
# Builds EspOS, or an app, for one of the boards in configs/.
#
#   tools/build.sh os         m5stack_core
#   tools/build.sh elf        m5stack_core apps/hello
#   tools/build.sh standalone m5stack_core apps/hello
#
# EOS_LANG=fr tools/build.sh os m5stack_core builds the interface in another language (see configs/lang_*.defaults).
# Extra arguments go to idf.py, e.g. `tools/build.sh os m5stack_core -p /dev/ttyUSB0 flash monitor`.
set -euo pipefail

usage() { sed -n '2,8p' "$0" | sed 's/^# \?//'; exit 2; }
[ $# -ge 2 ] || usage
root=$(cd "$(dirname "$0")/.." && pwd)
kind=$1 board=$2
shift 2
config="$root/configs/$board.defaults"
[ -f "$config" ] || { echo "Unknown board: $board. Known: $(cd "$root/configs" && ls | grep -v common | sed 's/\.defaults//' | tr '\n' ' ')"; exit 2; }
command -v idf.py >/dev/null || { echo "ESP-IDF is not active: run '. \$IDF_PATH/export.sh' first"; exit 2; }

case $kind in
    os) project=$root; build=$root/build/$board/os ;;
    elf|standalone)
        [ $# -ge 1 ] || usage
        [ -d "$1" ] || { echo "No such app directory: $1"; exit 2; }
        EOS_APP_DIR=$(cd "$1" && pwd)
        export EOS_APP_DIR
        shift
        project=$root/sdk/$kind
        build=$root/build/$board/$kind-$(basename "$EOS_APP_DIR") ;;
    *) usage ;;
esac

lang=${EOS_LANG:-en}
target=$(sed -n 's/^CONFIG_IDF_TARGET="\(.*\)"/\1/p' "$config")
defaults="$root/configs/common.defaults"
[ -f "$root/configs/common_$target.defaults" ] && defaults="$defaults;$root/configs/common_$target.defaults"
defaults="$defaults;$config"
if [ "$lang" != en ]; then
    [ -f "$root/configs/lang_$lang.defaults" ] || { echo "Unknown language: $lang. Known: en $(cd "$root/configs" && ls lang_* | sed 's/lang_//;s/\.defaults//' | tr '\n' ' ')"; exit 2; }
    defaults="$defaults;$root/configs/lang_$lang.defaults"
    build=$build-$lang
fi

goal=("$@")
if [ ${#goal[@]} -eq 0 ]; then
    if [ "$kind" = elf ]; then goal=(elf); else goal=(build); fi
fi
exec idf.py -C "$project" -B "$build" \
    -D IDF_TARGET="$target" \
    -D EOS_BOARD_ID="$board" \
    -D SDKCONFIG="$build/sdkconfig" \
    -D SDKCONFIG_DEFAULTS="$defaults" \
    "${goal[@]}"
