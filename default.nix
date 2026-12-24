# Entry point for non-flake use:  nix-build   /   nix-env -if .
{
  pkgs ? import <nixpkgs> { },
}:
pkgs.callPackage ./nix/package.nix { }
