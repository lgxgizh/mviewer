# ADR 042: upgrade baseline from Qt 6.8.0 to Qt 6.12.1 LTS

- Status: accepted
- Date: 2026-12-27

## Context

Qt 6.8.0 has reached the end of its open-source patch window (6.8.4+ is
commercial-only), leaving bundled third-party components without OSS security
fixes. Qt 6.12.1 LTS (released 2026-11-24) includes 500+ bug and security fixes
(including brotli 1.2.1 / CVE-2026-111497), keeps open-source patches active
until 2027-04-01, and is the last Qt 6 series supporting Windows 10 (1809+).

Note QTBUG-152918: Qt 6.12.1 added a `QMenu::resizeEvent()` override, breaking
forward binary compatibility with 6.12.0. Deployed packages must strictly pair
binaries with the matching Qt 6.12.1 DLL batch.

## Decision

Upgrade the repository baseline, CI workflows, and Windows fallback paths from
Qt 6.8.0 (and legacy local fallback 6.11.1) to **Qt 6.12.1 LTS**:

- Raise `cmake_minimum_required` to `3.25` in root `CMakeLists.txt` and the
  CI sanitizer gates (`tests/fuzz/hdr_decoder_ci`, `tests/fuzz/session_package_ci`).
- Pin `install-qt-action` to `6.12.1` across `ci.yml`, `nightly.yml`,
  `release.yml`, and `drmemory.yml` (keeping `win64_msvc2022_64` and
  `linux_gcc_64` with `qtimageformats`).
- Keep LGPLv3 dynamic linking only; no GPLv3-only modules (`Qt Graphs`,
  `Qt Canvas Painter`, etc.) or deprecated `Qt Charts`/`Qt Data Visualization`
  are referenced.
- Remove stale `Qt6*.dll` and Qt plugin directories in `installer/mviewer.nsi`
  before copying the new runtime during upgrade installs.
- Replace Qt 6.12.1 / 6.13-deprecated APIs in `src/`:
  - `QSortFilterProxyModel::invalidateFilter()` → `beginFilterChange()` /
    `endFilterChange(QSortFilterProxyModel::Direction::Rows)` in
    `src/directorytree.cpp`.
  - Redundant `QApplication::setActiveWindow(this)` calls in
    `src/imageviewer_browse.cpp`.
  - `QImage::mirrored(bool, bool)` → `QImage::flipped(Qt::Orientations)` in
    `src/thumbnail_orient.h` and `src/core/image/decoder/QtDecoder.cpp`.

## Consequences

- Linux GCC build + offscreen CTest + Mesa llvmpipe real-GL checks + `lrelease
  -fail-on-unfinished` (1,796 finished, 0 unfinished) were verified locally on
  Ubuntu 24.04 with Qt 6.12.1.
- Windows MSVC zero-warnings build, golden image regression, wide-gamut ICC
  rendering (`ColorProfileGetDisplayDefault`), and clean Win10/Win11 installer
  smoke must pass on CI / Windows before finalizing the release.
- Track Qt 6.12.2 / 6.12.3 patch updates before 2027-04-01 and evaluate
  migration to Qt 6.13 in 2027 Q2.
