# Packaging configs (used by .github/workflows/release.yml)

- Linux: AppImage via linuxdeploy (qt plugin), .deb via CPack DEB generator
  (Section: games; Depends: qt6-base, zlib). Flatpak manifest in
  packaging/flatpak/org.openblock.Launcher.json (runtime org.kde.Platform//6.8).
- Windows: CPack NSIS + portable zip (no installer dependencies; portable.txt
  marker supported by the launcher itself).
- macOS: CPack DragNDrop; universal build via CMAKE_OSX_ARCHITECTURES=x86_64;arm64.
