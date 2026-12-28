#!/usr/bin/env bash
# Installs the Linux graphics packages of CI (plan F12 Task 2) from one dated Ubuntu snapshot, prints their versions and
# selects lavapipe as the only Vulkan driver. For ubuntu-26.04 (resolute): its Vulkan headers and validation layer are 1.4.341.
#
# usage: bash scripts/ci/setup_linux_gfx.sh [more packages from the same snapshot]
#
# Only the calls below use the snapshot: the source list, the pin and the package index are private files, the system's apt
# configuration stays as it is. VK_DRIVER_FILES goes to $GITHUB_ENV (later steps); without that file it is only printed.
set -euo pipefail

SNAPSHOT=20261220T000000Z   # https://snapshot.ubuntu.com/ubuntu/<SNAPSHOT>/
PACKAGES=(clang-20 ninja-build libvulkan-dev vulkan-validationlayers vulkan-tools spirv-tools mesa-vulkan-drivers
          libxcb1-dev libxkbcommon-dev libxkbcommon-x11-dev libwayland-dev wayland-protocols weston xvfb xdotool "$@")

. /etc/os-release
if [ "$VERSION_CODENAME" != resolute ]; then
  echo "setup_linux_gfx.sh: needs Ubuntu 26.04 (resolute), this is $PRETTY_NAME" >&2
  exit 2
fi

dir=/var/lib/linux-gfx-apt
sudo mkdir -p "$dir/lists/partial"
for suite in resolute resolute-updates resolute-security; do
  echo "deb [arch=amd64 signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg]" \
       "https://snapshot.ubuntu.com/ubuntu/$SNAPSHOT/ $suite main universe"
done | sudo tee "$dir/sources.list"
# The runner image may be newer than the snapshot, and a -dev package needs exactly its library's version. Priority 1001
# makes the snapshot's version win, also as a downgrade; the packages notice names each one.
printf 'Package: *\nPin: origin snapshot.ubuntu.com\nPin-Priority: 1001\n' | sudo tee "$dir/preferences"
apt_options=(-o "Dir::Etc::sourcelist=$dir/sources.list" -o Dir::Etc::sourceparts=/dev/null
             -o "Dir::Etc::preferences=$dir/preferences" -o Dir::Etc::preferencesparts=/dev/null
             -o "Dir::State::lists=$dir/lists" -o APT::Update::Error-Mode=any)

# Downloads may be retried (plan F12, Global Constraints), and a retry is reported.
retry() {
  local i
  for i in 1 2 3; do
    "$@" && return 0
    echo "::warning title=download retry::apt-get try $i of 3 failed"
    [ "$i" -lt 3 ] && sleep $((i * 20))
  done
  return 1
}
retry sudo apt-get "${apt_options[@]}" update
retry sudo apt-get "${apt_options[@]}" install -y --no-install-recommends --allow-downgrades --download-only "${PACKAGES[@]}"
log=$(mktemp)
sudo env DEBIAN_FRONTEND=noninteractive apt-get "${apt_options[@]}" install -y --no-install-recommends --allow-downgrades \
  "${PACKAGES[@]}" | tee "$log"
# "The following packages will be DOWNGRADED:" and its indented name lines.
downgraded=$(awk '/DOWNGRADED:$/ { on = 1; next } !/^ / { on = 0 } on { $1 = $1; print }' "$log" | paste -sd ' ')

versions=$(dpkg-query -W -f '${Package} ${Version}\n' "${PACKAGES[@]}")
echo "$versions"
echo "::notice title=packages from snapshot $SNAPSHOT::${versions//$'\n'/%0A}%0Adowngraded: ${downgraded:-none}"

mapfile -t icds < <(dpkg -L mesa-vulkan-drivers | grep -E '/lvp_icd[^/]*\.json$')
if [ "${#icds[@]}" -ne 1 ]; then
  echo "setup_linux_gfx.sh: expected one lavapipe ICD in mesa-vulkan-drivers, found ${#icds[@]}: ${icds[*]-}" >&2
  exit 1
fi
echo "VK_DRIVER_FILES=${icds[0]}" | tee -a "${GITHUB_ENV:-/dev/null}"
