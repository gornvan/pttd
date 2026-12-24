#!/usr/bin/env bash
# Install, upgrade or remove p2td in your user Nix profile, using only Nix.
#
#   scripts/nix-install.sh [install|upgrade|remove|list] [FLAKE_REF]
#
# FLAKE_REF defaults to this checkout. Examples:
#   scripts/nix-install.sh                                   # this checkout
#   scripts/nix-install.sh install github:gornvan/pttd/v0.6.3  # a released tag
#
# Note: a checkout is read as a git tree, so new files must be `git add`-ed first.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
action="${1:-install}"
ref="${2:-$root}"

if ! command -v nix >/dev/null 2>&1; then
  echo "error: nix not found in PATH" >&2
  exit 1
fi

# Works whether or not flakes are enabled in the user's nix.conf.
nix_cmd=(nix --extra-experimental-features "nix-command flakes")

# Nix >= 2.30 renamed `profile install` to `profile add`.
if "${nix_cmd[@]}" profile add --help >/dev/null 2>&1; then
  add_verb=add
else
  add_verb=install
fi

case "$action" in
  install)
    "${nix_cmd[@]}" profile "$add_verb" "${ref}#p2td"
    ;;
  upgrade)
    "${nix_cmd[@]}" profile upgrade p2td
    ;;
  remove)
    "${nix_cmd[@]}" profile remove p2td
    exit 0
    ;;
  list)
    "${nix_cmd[@]}" profile list
    exit 0
    ;;
  *)
    echo "usage: $0 [install|upgrade|remove|list] [FLAKE_REF]" >&2
    exit 2
    ;;
esac

echo
echo "p2td is ready: $(command -v p2td || echo '~/.nix-profile/bin/p2td (open a new shell if it is not on PATH yet)')"

# p2td reads key/button events from /dev/input, which needs the 'input' group.
if ! id -nG | tr ' ' '\n' | grep -qx input; then
  cat >&2 <<'EOF'

note: your user is not in the 'input' group, so p2td cannot use evdev.
  On NixOS add to your configuration, then rebuild and log in again:
    users.users.<your-name>.extraGroups = [ "input" ];
  (On X11 p2td falls back to XRecord, which needs no group.)
EOF
fi
