#!/usr/bin/env bash
# Practice networks for module 19. They are built in software and disappear at a reboot.
# The network connection of the Pi itself is not touched, so your SSH session is safe.
#   sudo bash rooms.sh kernel   left -- mid -- right, the kernel of "mid" is the router (lessons 1, 2)
#   sudo bash rooms.sh house    laptop -- pi -- house, "pi" has an eth0 and a wlan0     (lesson 5)
#   sudo bash rooms.sh wire     puts tunL in "left" and tunR in "right", one network    (tutorial)
#   sudo bash rooms.sh router   the same, but two networks                              (lab)
#   sudo bash rooms.sh down     removes everything again
set -euo pipefail

# These names belong to this script. Deleting a room deletes the cables that end in it.
down() {
  local room
  for room in left mid right laptop pi house; do
    ip netns del "$room" 2>/dev/null || true
  done
}

rooms() {
  local room
  for room in "$@"; do
    ip netns add "$room"
    ip -n "$room" link set lo up
    # A new room copies this setting from the Pi, which may be a router at the moment.
    ip netns exec "$room" sysctl -qw net.ipv4.ip_forward=0
  done
}

# cable ROOM INTERFACE ADDRESS  ROOM INTERFACE ADDRESS
cable() {
  ip link add "$2" netns "$1" type veth peer name "$5" netns "$4"
  ip -n "$1" addr add "$3" dev "$2"
  ip -n "$4" addr add "$6" dev "$5"
  ip -n "$1" link set "$2" up
  ip -n "$4" link set "$5" up
}

# plug INTERFACE ROOM ADDRESS: moves one end of a running TUN program into a room
plug() {
  ip link set "$1" netns "$2"
  ip -n "$2" addr add "$3" dev "$1"
  ip -n "$2" link set "$1" up
}

need_tun() {
  if ! ip link show tunL >/dev/null 2>&1 || ! ip link show tunR >/dev/null 2>&1; then
    echo "tunL and tunR are not here. Start the C++ program first; it creates them." >&2
    exit 1
  fi
}

case "${1:-}" in
  kernel)
    down; rooms left mid right
    cable left eth0 10.1.0.2/24   mid toleft 10.1.0.1/24
    cable right eth0 10.2.0.2/24  mid toright 10.2.0.1/24
    ip -n left route add default via 10.1.0.1
    ip -n right route add default via 10.2.0.1
    ;;
  house)
    down; rooms laptop pi house
    cable laptop eth0 192.168.50.10/24  pi eth0 192.168.50.1/24
    cable pi wlan0 192.168.1.50/24      house lan 192.168.1.1/24
    ip -n laptop route add default via 192.168.50.1
    ip -n pi route add default via 192.168.1.1
    ;;
  wire)
    need_tun; down; rooms left right
    plug tunL left 10.5.0.1/24
    plug tunR right 10.5.0.2/24
    ;;
  router)
    need_tun; down; rooms left right
    plug tunL left 10.1.0.2/24
    plug tunR right 10.2.0.2/24
    ip -n left route add default dev tunL
    ip -n right route add default dev tunR
    ;;
  down) down ;;
  *) echo "usage: sudo bash rooms.sh kernel|house|wire|router|down" >&2; exit 2 ;;
esac
