#!/bin/sh
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
prefix=${PREFIX:-/usr/local}
destination=${DESTDIR:-}

cd "$project_dir"
cargo build --release

install -Dm755 target/release/rustde "$destination$prefix/bin/rustde"
install -Dm755 target/release/rustde-shell "$destination$prefix/bin/rustde-shell"
install -Dm755 dist/rustde-session "$destination$prefix/bin/rustde-session"
install -Dm644 dist/rustde.desktop "$destination$prefix/share/wayland-sessions/rustde.desktop"
install -Dm644 README.md "$destination$prefix/share/doc/rustde/README.md"
install -Dm644 compositor/SMITHAY-LICENSE.txt "$destination$prefix/share/licenses/rustde/SMITHAY-LICENSE.txt"

printf 'RustDE installed under %s\n' "$destination$prefix"

