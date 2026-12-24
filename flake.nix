{
  description = "p2td - system-wide push-to-talk as a user-space tool";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAllSystems = nixpkgs.lib.genAttrs systems;

      # A flake cannot know which git tag it was fetched from, so the version is
      # a date, following the nixpkgs convention for unreleased snapshots.
      date = self.lastModifiedDate;
      version = "0-unstable-${builtins.substring 0 4 date}-${builtins.substring 4 2 date}-${builtins.substring 6 2 date}";
    in
    {
      packages = forAllSystems (
        system:
        let
          p2td = nixpkgs.legacyPackages.${system}.callPackage ./nix/package.nix { inherit version; };
        in
        {
          inherit p2td;
          default = p2td;
        }
      );

      # For use in a NixOS / Home Manager config:
      #   nixpkgs.overlays = [ inputs.p2td.overlays.default ];
      #   environment.systemPackages = [ pkgs.p2td ];
      overlays.default = final: _prev: {
        p2td = final.callPackage ./nix/package.nix { inherit version; };
      };

      apps = forAllSystems (system: {
        default = {
          type = "app";
          program = nixpkgs.lib.getExe self.packages.${system}.p2td;
          meta = self.packages.${system}.p2td.meta;
        };
      });

      formatter = forAllSystems (system: nixpkgs.legacyPackages.${system}.nixfmt);
    };
}
