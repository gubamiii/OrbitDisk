#!/bin/sh
# Optional end-to-end check on a Mac. Run in a logged-in desktop session.
set -eu
[ "$(uname -s)" = Darwin ] || { echo 'Проверка предназначена для macOS.' >&2; exit 1; }
app="${1:-/Applications/OrbitDisk.app}"
app=$(cd -P "$app" && pwd -P)
bin="$app/Contents/MacOS/OrbitDisk"
[ -f "$bin" ] && [ -x "$bin" ] || { echo 'Не найден исполняемый файл OrbitDisk.' >&2; exit 1; }
header=$(/usr/bin/od -An -N 12 -tx1 "$bin" | /usr/bin/tr -d '[:space:]')
[ "$header" = cffaedfe0c00000100000000 ] || { echo 'Ожидался Mach-O arm64.' >&2; exit 1; }
/usr/bin/codesign --verify --deep --strict --verbose=2 "$app"

umask 077
fixture=$(/usr/bin/mktemp -d "${TMPDIR:-/tmp}/OrbitDisk-check.XXXXXXXX")
fixture=$(cd -P "$fixture" && pwd -P)
cleanup() {
    # All names are literal, relative to the private directory just created.
    /bin/rm -f "$fixture/loop" "$fixture/empty" "$fixture/main.dat" \
        "$fixture/Каталог/hard-link" "$fixture/Каталог/ёж.txt"
    /bin/rmdir "$fixture/Каталог" "$fixture" 2>/dev/null || true
}
trap cleanup 0
trap 'exit 1' HUP INT TERM
/bin/mkdir "$fixture/Каталог"
printf 'OrbitDisk' > "$fixture/main.dat"
printf 'abc' > "$fixture/Каталог/ёж.txt"
: > "$fixture/empty"
/bin/ln "$fixture/main.dat" "$fixture/Каталог/hard-link"
/bin/ln -s . "$fixture/loop"

output=$("$bin" --self-test "$fixture")
printf '%s\n' "$output"
case "$output" in
    "files=4 folders=1 logical=12 repeated=1 skipped=1 errors=0 "*) ;;
    *) echo 'Не совпали размеры или счётчики.' >&2; exit 1 ;;
esac
[ "$(/bin/cat "$fixture/main.dat")" = OrbitDisk ]
[ "$(/bin/cat "$fixture/Каталог/ёж.txt")" = abc ]
[ ! -s "$fixture/empty" ] && [ -L "$fixture/loop" ] || exit 1
[ "$(/usr/bin/stat -f %i "$fixture/main.dat")" = "$(/usr/bin/stat -f %i "$fixture/Каталог/hard-link")" ]
if "$bin" --self-test "$fixture/loop" >/dev/null 2>&1; then
    echo 'Сканер принял символьную ссылку за папку.' >&2
    exit 1
else
    status=$?
    [ "$status" -eq 2 ] || { echo "Неожиданный код завершения $status" >&2; exit 1; }
fi
printf '%s\n' 'Проверка OrbitDisk завершена успешно.'
