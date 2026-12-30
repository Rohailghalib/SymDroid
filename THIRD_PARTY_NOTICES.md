# Third-party notices

SymDroid is built on Qembian and other third-party work. Those projects keep their own licenses and copyright notices. This file cites the license files found in the local Qembian checkouts. It does not replace those files.

Nokia firmware, Nokia SDK files, and generated firmware packs are **not** covered by these notices and are **not** part of SymDroid's public source.

## Qembian

License file found at:

- `qembian/LICENSE`
- `qembian-wt-internet-9108/LICENSE` (same Qembian worktree license text)
- WSL checkouts also carry `LICENSE`, including `/home/mrroh/qembian/LICENSE`, `/home/mrroh/qembian-wt-combined-7e69/LICENSE`, and the release source tree `/home/mrroh/qembian-wt-symdroid-b0c0/LICENSE`

Qembian licensing, as stated in `qembian/LICENSE`:

> Unless a file or the list below says otherwise, the code and documentation in this repository are under the MIT License:
>
> Copyright (c) 2026 qembian contributors

The MIT permission notice in that file must be included in all copies or substantial portions of the Software.

Exceptions named in `qembian/LICENSE`:

- **Eclipse Public License 1.0** (https://www.eclipse.org/legal/epl-v10.html): modifications of and code built into the Symbian Foundation's EPL projects:
  - `patches/kernelhwsrv/`
  - `patches/qemu-baseport/`
  - `personalities/*/patches/`
  - `src/standins/`
  - `patches/elf2e32_next/`
  - and any other file whose header names the EPL
- **GNU General Public License, version 2 or later**: the QEMU board and devices and the QEMU patches:
  - `src/qemu-syborg/`
  - `patches/qemu-modern/`
  - `patches/qemu-unused/`
  - and any other file whose header names the GPL

`qembian/README.md` further states:

- The hosted kernel (`src/hosted`) is under the EPL-1.0, like the kernel it is built into.
- The fake modem core (`src/qemu-syborg/hw/arm/syborg_modem_core.*`), used by both QEMU and the hosted kernel, is dual licensed GPL-2.0-or-later OR EPL-1.0.
- Third-party sources (QEMU, the Symbian Foundation packages, toolchains) are fetched at build time (`sources.lock`) and keep their own licenses.
- Nokia firmware and SDKs are not part of the Qembian repository and are not covered by these terms.

Stand-in drivers in `qembian/src/standins/` carry headers of the form:

> Copyright (c) 2026 qembian contributors. Licensed under the Eclipse Public License v1.0.

Keep `qembian/LICENSE`, file headers, and `qembian/README.md` credit and license sections unchanged when redistributing Qembian-derived source.

Qembian credits, from `qembian/README.md`:

- Syborg, the Symbian virtual platform: QEMU board and devices by CodeSourcery, Syborg board support package by Nokia and contributors, released through the Symbian Foundation
- Symbian Foundation and Nokia, for EKA2 kernel and platform sources under the Eclipse Public License
- QEMU and its contributors
- fedor4ever, for elf2e32_next and GCC4Symbian
- EKA2L1 and its contributors

## Sources fetched at build time

Pinned in `qembian/sources.lock` and `qembian/android/native/sources.lock`. These are not vendored in the SymDroid documentation tree. They keep their upstream licenses, including:

- Symbian Foundation packages (`kernelhwsrv`, `adapt.Qemu`, graphics, LinuxBuild) — Eclipse Public License
- QEMU 11.1.3 — GPL-2.0-or-later
- CodeSourcery / GCC toolchains — their upstream GCC and related licenses
- glib 2.86.5 and pixman 0.46.4 — their upstream licenses
- Linux kernel source used by hosted builds — GPL-2.0

## Private Nokia material

The following are proprietary and are not licensed under Qembian's MIT/EPL/GPL terms:

- Nokia firmware flash files and composed ROMs
- Nokia S60 3rd Edition FP1 SDK
- Nokia Symbian^3 SDK

Obtain those only through lawful means for hardware or archives you own. Do not redistribute them with SymDroid.
