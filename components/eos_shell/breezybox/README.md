The `.c` files in this directory are copies from
[BreezyBox](https://github.com/valdanylchuk/breezybox) (commit 742be2d, MIT, see `LICENSE`),
unmodified except `more.c`: it stops when its input ends, instead of waiting forever.

`breezy_vfs.h` and `breezy_cmd.h` were rewritten for EspOS: they connect the commands to `eos_core`.
