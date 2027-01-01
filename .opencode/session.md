# Project: AcreetionOS Media Writer

Fork of Fedora Media Writer, rebranded for AcreetionOS. Hosted at:
- **GitHub**: https://github.com/spivanatalie64/AcreetionMediaWriter

## Git remotes
- `origin` — GitHub (spivanatalie64/AcreetionMediaWriter)
- `upstream` — FedoraQt/MediaWriter (original)

## Stack
- **Linux**: native GTK frontend in `src/gtk/` (GTK3 default, GTK4 via `-DMW_GTK4=ON`),
  GLib/GIO helper in `src/helper/linux/` (no Qt). Deps: gtk3, libsoup3, json-glib, xz.
- **Windows/macOS**: Qt 6 frontend in `src/app/` + platform helpers.
- Build: `cmake -B build && cmake --build build`

## Arch Linux packaging
- Stable: `dist/archlinux/PKGBUILD`
- Development: `dist/archlinux/mediawriter-git/PKGBUILD`
