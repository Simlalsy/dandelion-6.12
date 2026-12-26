#!/system/bin/sh
# t185: seed only once on first boot; preserve explicit user changes afterward.
KEY=show_ime_with_hard_keyboard
MARKER=/data/misc/t185_ime_default_seeded
if [ -e "$MARKER" ]; then
    echo "T185_IME_DEFAULT already_seeded"
    exit 0
fi
attempt=0
while [ "$attempt" -lt 15 ]; do
    if /system/bin/settings put secure "$KEY" 1; then
        value=$(/system/bin/settings get secure "$KEY")
        if [ "$value" = "1" ] && : > "$MARKER"; then
            echo "T185_IME_DEFAULT seeded=1"
            exit 0
        fi
    fi
    attempt=$((attempt + 1))
    sleep 2
done
echo "T185_IME_DEFAULT failed attempt=$attempt"
exit 1
