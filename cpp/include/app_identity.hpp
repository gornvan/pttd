#pragma once

// Application ID used with desktop portals and as the Qt desktop file name.
// Portals match it against the basename of an installed .desktop file, so the
// install rules in CMakeLists.txt install packaging/p2td.desktop under this name.
inline constexpr const char *kAppId = "io.github.gornvan.p2td";
