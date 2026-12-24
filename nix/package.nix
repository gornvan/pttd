{
  lib,
  stdenv,
  cmake,
  pkg-config,
  qt6,
  libx11,
  libxtst,
  libpulseaudio,
  python3,
  pulseaudio,
  xdg-utils,
  glib,
  version ? "0-unstable",
}:

stdenv.mkDerivation {
  pname = "p2td";
  inherit version;

  # Only the parts of the tree the build reads, so editing README/CI/Nix files
  # does not trigger a rebuild. (Not a function argument: callPackage would
  # auto-fill an argument named `src` from nixpkgs' deprecated top-level alias.)
  # nixpkgs replaces this with fetchFromGitHub.
  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../cpp
      ../packaging
      ../.github/scripts/vendor
      (lib.fileset.fileFilter (file: file.hasExt "py") ../.github/scripts)
    ];
  };

  strictDeps = true;

  # CMakeLists.txt lives in cpp/ but also reads ../packaging and ../.github/scripts/vendor.
  cmakeDir = "../cpp";

  nativeBuildInputs = [
    cmake
    pkg-config
    qt6.wrapQtAppsHook
  ];

  buildInputs = [
    qt6.qtbase
    qt6.qtsvg
    libx11
    libxtst
    libpulseaudio
    python3 # runtime interpreter for the p2td-watch-* helper scripts (shebangs get patched)
  ]
  ++ lib.optional stdenv.hostPlatform.isLinux qt6.qtwayland;

  cmakeFlags = [ (lib.cmakeBool "p2td_INSTALL_TOOLS" true) ];

  # p2td starts helper programs by bare name (pactl, xdg-open, gio), so they must
  # be on PATH at runtime; a Nix package has no global PATH to rely on.
  preFixup = ''
    qtWrapperArgs+=(--prefix PATH : ${
      lib.makeBinPath [
        pulseaudio
        xdg-utils
        glib
      ]
    })
  '';

  meta = {
    description = "System-wide push-to-talk as a user-space tool";
    homepage = "https://github.com/gornvan/pttd";
    license = lib.licenses.mit;
    platforms = lib.platforms.linux;
    mainProgram = "p2td";
  };
}
