# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# As root in Ubuntu 24.04, once: what Wine, Vulkan and the films need, a user "player", the downloads unpacked in its ~/run.   setup.sh <folder with the downloads>
# The downloads: wine-proton-11.0-3-amd64-wow64.tar.xz (github.com/Kron4ek/Wine-Builds), vkd3d-proton-3.2.tar.zst (github.com/HansKristian-Work/vkd3d-proton), dxvk-3.2.1.tar.gz (github.com/doitsujin/dxvk)
export D=$(realpath "$1")
set -e; export DEBIAN_FRONTEND=noninteractive
(apt-get update -qq && apt-get install -y -qq --no-install-recommends mesa-vulkan-drivers vulkan-tools libvulkan1 libgl1 libegl1 libfreetype6 libfontconfig1 libgnutls30 \
  libx11-6 libxext6 libxcursor1 libxi6 libxrandr2 libxrender1 libxfixes3 libxcomposite1 libxinerama1 libxxf86vm1 libxkbcommon0 libxkbregistry0 libwayland-client0 libwayland-egl1 \
  libpulse0 libasound2t64 libasound2-plugins libudev1 libusb-1.0-0 libsdl2-2.0-0 libdbus-1-3 libcups2t64 libunwind8 fonts-liberation xz-utils zstd x11-utils imagemagick xdotool procps \
  libgstreamer1.0-0 libgstreamer-plugins-base1.0-0 libgstreamer-gl1.0-0 gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-libav) > /root/apt.log 2>&1 || { tail -20 /root/apt.log; exit 1; } &
id player >/dev/null 2>&1 || useradd -m -s /bin/bash player
wait $!
usermod -aG video,render,audio player 2>/dev/null || true
su player -c 'mkdir -p ~/run && cd ~/run
for a in wine:wine-proton-11.0-3-amd64-wow64.tar.xz vkd3d:vkd3d-proton-3.2.tar.zst dxvk:dxvk-3.2.1.tar.gz; do n=${a%%:*}; [ -d $n ] || { mkdir $n && tar -xf $D/${a#*:} -C $n --strip-components=1; } & done; wait; ls; ls vkd3d dxvk wine/bin; wine/bin/wine --version'
