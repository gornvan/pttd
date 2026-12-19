# Vendored Linux UAPI header

`input-event-codes.h` is a copy of the Linux kernel's
`include/uapi/linux/input-event-codes.h`. It is newer than the headers shipped by
some distros (it defines e.g. `BTN_GRIPL`), which is one reason it is vendored.

- License: `GPL-2.0-only WITH Linux-syscall-note` (see the SPDX line in the file).
  The Linux-syscall-note exception states that programs which merely use the
  kernel's userspace API headers are not derivative works of the kernel, so it
  does not affect the license of p2td itself (MIT, see the top-level `LICENSE`).
- Purpose: gives the C++ app and the Python helper scripts one shared set of
  `KEY_*` / `BTN_*` names regardless of the build host's installed kernel headers.
  Regenerate the lookup tables after updating it with
  `.github/scripts/gen-evdev-code-tables.py`.
