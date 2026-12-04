#!/usr/bin/env bash
# Builds the .deb for Ubuntu 24.04 and newer from the AppDir that
# build-appimage.sh deployed (the same executable, Qt, QML modules and libmpv).
#
#   packaging/linux/build-deb.sh APPDIR VERSION OUTPUT_DIR
#
# VERSION is release-version.sh's version (0.0.1-beta.22); the package's is
# the same with "~" before the pre-release (0.0.1~beta.22), so that a release
# sorts above its betas.
#
# The package carries what Ubuntu does not have in the pinned versions: Qt
# (with its ICU), libmpv and its FFmpeg, libplacebo and libass. Every other
# library in the AppDir came from an Ubuntu package of the build system: it is
# left out, and the package depends on it instead (dpkg-shlibdeps over every
# executable, library and plugin), except the few that only the pinned libmpv
# stack uses and whose sonames Ubuntu moves between releases (libunibreak5 in
# 24.04 is libunibreak7 in 26.10): those stay in, with their Debian copyright
# files. Run it on Ubuntu 24.04, the oldest system
# the package supports, with the build dependencies installed.
#
# Layout: /opt/jellyfin-desktop-next (bin, lib, plugins, qml, translations, as
# in the AppDir, found through its qt.conf and $ORIGIN runpaths), the command
# /usr/bin/jellyfin-desktop-next, the desktop entry, icons and AppStream
# metadata under /usr/share, the licences in /usr/share/doc/jellyfin-desktop-next.
set -euo pipefail

appdir=$(realpath "${1:?usage: build-deb.sh APPDIR VERSION OUTPUT_DIR}")
version=${2:?}
output=$(realpath -m "${3:?}")
root=$(cd "$(dirname "$0")/../.." && pwd)
here="$root/packaging/linux"
app_id=io.github.devln737.JellyfinDesktopNext
package=jellyfin-desktop-next
exe=jellyfin-desktop
deb_version=${version/-/\~}

work="$output/deb-work"
stage="$work/root"
opt="$stage/opt/$package"
doc="$stage/usr/share/doc/$package"
rm -rf "$work"
mkdir -p "$opt" "$doc" "$stage/usr/bin" "$stage/usr/share/applications" "$stage/usr/share/metainfo" "$stage/DEBIAN"

for dir in bin lib plugins qml translations; do
  if [[ -d "$appdir/usr/$dir" ]]; then cp -a "$appdir/usr/$dir" "$opt/"; fi
done
test -x "$opt/bin/$exe"
test -f "$opt/bin/qt.conf"
# OpenGL under Wayland (build-appimage.sh deploys it).
test -f "$opt/plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so"

# The libraries the package keeps; any other one must come from an Ubuntu
# package, which the package then depends on.
bundled() {
  case "$1" in
    libQt6*|libicu*.so.*|libmpv.so*|libavcodec.so*|libavformat.so*|libavutil.so*|libavfilter.so*| \
    libavdevice.so*|libswscale.so*|libswresample.so*|libpostproc.so*|libplacebo.so*|libass.so*) return 0 ;;
  esac
  return 1
}
# From the build system, kept: their package names change between releases.
from_system() {
  case "$1" in
    libunibreak.so*|libdav1d.so*) return 0 ;;
  esac
  return 1
}
mkdir -p "$doc/system"
unowned=()
while IFS= read -r lib; do
  base=$(basename "$lib")
  bundled "$base" && continue
  owner=$(dpkg -S "*/$base" 2>/dev/null | grep -v '^diversion' | head -n 1 | cut -d: -f1 || true)
  if [[ -n "$owner" ]] && from_system "$base"; then
    cp -L "/usr/share/doc/$owner/copyright" "$doc/system/$owner.copyright"
    echo "$base: $owner $(dpkg-query -W -f='${Version}' "$owner")" >> "$doc/system/README.txt"
  elif [[ -n "$owner" ]]; then
    rm "$lib"
  else
    unowned+=("$base")
  fi
done < <(find "$opt/lib" -maxdepth 1 \( -type f -o -type l \) -name '*.so*' | sort)
if (( ${#unowned[@]} )); then
  echo "libraries in the AppDir that neither the package keeps nor an Ubuntu package provides: ${unowned[*]}" >&2
  exit 1
fi

# The command keeps the executable's name in argv[0], which X11's WM_CLASS
# comes from (StartupWMClass); /usr/bin/jellyfin-desktop is left to the 2.x
# client, which can be installed alongside.
cat > "$stage/usr/bin/$package" <<SCRIPT
#!/bin/bash
exec -a $exe /opt/$package/bin/$exe "\$@"
SCRIPT
chmod 755 "$stage/usr/bin/$package"
sed -E "s|^Exec=$exe |Exec=$package |" "$here/$app_id.desktop" > "$stage/usr/share/applications/$app_id.desktop"
grep -q "^Exec=$package " "$stage/usr/share/applications/$app_id.desktop"
install -m 644 "$here/$app_id.metainfo.xml" "$stage/usr/share/metainfo/$app_id.metainfo.xml"
install -Dm 644 "$root/packaging/icons/$package.svg" "$stage/usr/share/icons/hicolor/scalable/apps/$package.svg"
install -Dm 644 "$root/packaging/icons/$package.png" "$stage/usr/share/icons/hicolor/256x256/apps/$package.png"

# Licences: the program's and those of the bundled libraries (the system's
# libraries bring their own with their packages).
install -m 644 "$root/LICENSE" "$root/LICENSES.md" "$root"/packaging/licenses/*.txt "$doc/"
{
  echo "Jellyfin Desktop Next"
  echo "Source: https://github.com/DevLn737/jellyfin-desktop-next"
  echo
  echo "The program is licensed under the GNU General Public License, version 2"
  echo "or later (LICENSE, LICENSES.md). The libraries in /opt/$package/lib"
  echo "(Qt, ICU, libmpv, FFmpeg, libplacebo, libass) are listed with their"
  echo "licences in THIRD-PARTY-NOTICES.txt; the licence texts are next to it."
  echo "Libraries taken from Ubuntu 24.04 are listed in system/README.txt, with"
  echo "their packages' copyright files."
} > "$doc/copyright"

# Dependencies: every library the ELF files need that the package does not
# carry, resolved to the Ubuntu packages of the build system.
elves=()
while IFS= read -r -d '' file; do
  if [[ $(head -c 4 "$file" | od -An -c | tr -d ' ') == '177ELF' ]]; then elves+=("$file"); fi
done < <(find "$opt" -type f -print0)
mkdir -p "$work/shlibs/debian"
printf 'Source: %s\n\nPackage: %s\nArchitecture: amd64\n' "$package" "$package" > "$work/shlibs/debian/control"
depends=$(cd "$work/shlibs" && dpkg-shlibdeps -O -l"$opt/lib" --ignore-missing-info "${elves[@]}" 2>"$work/shlibdeps.log" |
  sed -n 's/^shlibs:Depends=//p') || { cat "$work/shlibdeps.log" >&2; exit 1; }
grep -v -e "diversion" -e "useless dependency" "$work/shlibdeps.log" >&2 || true
test -n "$depends"
# ca-certificates: GnuTLS and OpenSSL read the system's CA store.
depends="$depends, ca-certificates"

find "$stage" -type d -exec chmod 755 {} +
size=$(du -sk --exclude=DEBIAN "$stage" | cut -f1)
cat > "$stage/DEBIAN/control" <<CONTROL
Package: $package
Version: $deb_version
Architecture: amd64
Maintainer: Jellyfin Desktop Next <62370135+DevLn737@users.noreply.github.com>
Installed-Size: $size
Depends: $depends
Recommends: libgl1-mesa-dri, mesa-va-drivers, xdg-desktop-portal
Section: video
Priority: optional
Homepage: https://github.com/DevLn737/jellyfin-desktop-next
Description: Jellyfin client for watching together
 A desktop client for Jellyfin servers, built with Qt Quick and mpv: the
 library, music, live TV and synchronised watching in rooms.
CONTROL

mkdir -p "$output"
deb="$output/${package}_${deb_version}_amd64.deb"
dpkg-deb --root-owner-group -Zxz --build "$stage" "$deb"
dpkg-deb --info "$deb"
echo "deb: $deb ($(du -h "$deb" | cut -f1))"
