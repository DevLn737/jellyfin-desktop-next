#!/usr/bin/env bash
# Installs the .deb on a clean Ubuntu (a container: ubuntu:24.04 and newer) as a
# user would, with apt and its recommended packages, then runs the installed
# program's smoke test (opens the window, visits every page, exits with 0) on
# X11 (Xvfb) and on Wayland (a headless Weston, in a Russian locale as a
# desktop starts it), both with Mesa's software renderer, and removes the
# package again.
#
#   packaging/linux/smoke-deb.sh DEB        (inside the container, as root)
set -euo pipefail

deb=$(realpath "${1:?usage: smoke-deb.sh DEB}")
package=jellyfin-desktop-next
. /etc/os-release
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
# Only the package and the test's display servers: everything else it needs
# must come from its own dependencies.
apt-get install -y -qq "$deb" xvfb xauth weston locales >/dev/null
sed -i 's/^# *ru_RU.UTF-8/ru_RU.UTF-8/' /etc/locale.gen
locale-gen >/dev/null
echo "$PRETTY_NAME: $(dpkg-query -W -f='${Package} ${Version}' "$package")"

# Every library the program, its libraries, Qt's plugins and QML modules need
# must be on the system: in the package or one of its dependencies.
missing=$(find "/opt/$package" -type f -name '*.so*' -print0 -o -type f -perm -u+x -print0 |
  { xargs -0 -r ldd 2>/dev/null || true; } | awk '/not found/ {print $1}' | sort -u)
if [[ -n "$missing" ]]; then
  echo "libraries missing after installing the package: $(echo $missing)" >&2
  exit 1
fi
desktop=/usr/share/applications/io.github.devln737.JellyfinDesktopNext.desktop
grep -q "^Exec=$package " "$desktop"
test -f "/usr/share/icons/hicolor/scalable/apps/$package.svg"
test -f "/usr/share/doc/$package/copyright"

export LIBGL_ALWAYS_SOFTWARE=1
export XDG_RUNTIME_DIR=$(mktemp -d)
chmod 700 "$XDG_RUNTIME_DIR"

# X11
Xvfb :99 -screen 0 1920x1080x24 -nolisten tcp &
xvfb=$!
weston=""
trap 'kill $xvfb $weston 2>/dev/null || true' EXIT
for _ in $(seq 50); do [[ -e /tmp/.X11-unix/X99 ]] && break; sleep 0.1; done
DISPLAY=:99 QT_QPA_PLATFORM=xcb timeout 120 "$package" --smoke
echo "X11: passed"

# Wayland, as a GNOME or KDE session starts it: no QT_QPA_PLATFORM, so Qt
# picks Wayland from WAYLAND_DISPLAY (and must not need X11 for it).
weston --backend=headless --renderer=gl --socket=wayland-test --width=1920 --height=1080 --idle-time=0 >"$XDG_RUNTIME_DIR/weston.log" 2>&1 &
weston=$!
for _ in $(seq 100); do [[ -S "$XDG_RUNTIME_DIR/wayland-test" ]] && break; sleep 0.1; done
[[ -S "$XDG_RUNTIME_DIR/wayland-test" ]] || { cat "$XDG_RUNTIME_DIR/weston.log" >&2; exit 1; }
# No DISPLAY: a fallback to X11 would hide a broken Wayland start.
log=$(mktemp)
env -u DISPLAY WAYLAND_DISPLAY=wayland-test XDG_SESSION_TYPE=wayland LC_ALL=ru_RU.UTF-8 \
  timeout 120 "$package" --smoke 2>&1 | tee "$log"
test "${PIPESTATUS[0]}" -eq 0
if grep -q 'Failed to load client buffer integration' "$log"; then
  echo "Wayland: the wayland-egl plugin did not load" >&2
  exit 1
fi
echo "Wayland: passed"

apt-get remove -y -qq "$package" >/dev/null
if [[ -e "/opt/$package" || -e "/usr/bin/$package" || -e "$desktop" ]]; then
  echo "files left after removing the package" >&2
  exit 1
fi
echo "smoke test of the .deb passed on $PRETTY_NAME"
