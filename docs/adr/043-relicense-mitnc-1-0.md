# ADR 043: switch project license from MIT to MITNC-1.0

- Status: accepted
- Date: 2026-12-30

## Context

Previously MViewer was licensed under the standard MIT License. Project
ownership is consolidated (`lgxgizh`), enabling relicensing of MViewer's own
source code while preserving third-party upstream notices unchanged.

## Decision

Switch MViewer's license from MIT to the frozen **MIT + NO CLAUDE License
(MITNC-1.0)** (`SPDX-License-Identifier: LicenseRef-MITNC-1.0`, source text from
`the-shop/mitnc` `versions/MITNC-1.0/LICENSE`) with copyright notice
`Copyright (c) 2026 MViewer Contributors`:

- Replace root `LICENSE` verbatim (copyright line updated).
- Update `README.md` license badge and license section, `CONTRIBUTING.md`, and
  `CHANGELOG.md`.
- Update all `SPDX-License-Identifier` headers in `src/` and `tests/` from
  `MIT` to `LicenseRef-MITNC-1.0`.
- Keep third-party licenses untouched (e.g. `resources/icons/LICENSE-lucide`,
  LibRaw, libjpeg-turbo, Qt 6.12.1 LGPLv3 dynamic linking).

## Consequences

- `MITNC-1.0` is a custom **source-available** license, not OSI-approved open
  source (it excludes Anthropic, PBC and its affiliates). GitHub displays the
  repository license as `Other`.
- Previously released versions/copies distributed under MIT remain under MIT;
  this change applies prospectively from this commit onward.
- Note: `src/core/compare/Histogram.h` only had its SPDX comment header updated;
  no architectural behavior changed.
