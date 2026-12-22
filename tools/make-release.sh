#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Package prebuilt native binaries; this script never builds them.
set -eu
TMPDIR=${TMPDIR:-/tmp}
export TMPDIR
LC_ALL=C
export LC_ALL
root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd -P)
die() { printf 'make-release: %s\n' "$*" >&2; exit 1; }
usage() {
    cat <<'HELP'
Usage: tools/make-release.sh --version VER [--arch x86_64|aarch64] [--engine BIN] [--out DIR] [--no-run] [--with-source] [--source-only]
  --arch x86_64|aarch64   Default: host architecture
  --engine BIN          Default: build/ARCH_rel/openreflux
  --out DIR             Default: build-release (relative to current directory)
  --no-run              Omit the self-extracting installer
  --with-source         Also package committed source from git HEAD
  --source-only         Package only committed source (no binaries required)
SOURCE_DATE_EPOCH defaults to the HEAD commit timestamp, or 0 without git.
Source changes must be committed before creating a source release.
HELP
}
ver='' arch='' engine='' out=build-release no_run=0 with_source=0 source_only=0
while [ "$#" -gt 0 ]; do
    case $1 in
        --version|--arch|--engine|--out)
            [ "$#" -ge 2 ] && [ -n "$2" ] || die "missing value for $1"
            case $1 in
                --version) ver=$2 ;; --arch) arch=$2 ;;
                --engine) engine=$2 ;; --out) out=$2 ;;
            esac
            shift 2 ;;
        --no-run) no_run=1; shift ;;
        --with-source) with_source=1; shift ;;
        --source-only) source_only=1; with_source=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "unknown option: $1" ;;
    esac
done
[ -n "$ver" ] || die '--version is required'
case $ver in [!0-9]*|*[!A-Za-z0-9._+-]*) die 'invalid version' ;; esac
host=$(uname -m)
case $host in amd64) host=x86_64 ;; arm64) host=aarch64 ;; esac
[ -n "$arch" ] || arch=$host
case $arch in x86_64|aarch64) ;; *) die "unsupported architecture: $arch" ;; esac
grep -qx 'OPENREFLUX_CLEAN_ROOM_SOURCE' "$root/CLEAN_ROOM.md" || die 'clean-room marker missing'
if [ -z "${SOURCE_DATE_EPOCH:-}" ]; then
    SOURCE_DATE_EPOCH=$(git -C "$root" log -1 --format=%ct 2>/dev/null) || SOURCE_DATE_EPOCH=0
fi
case $SOURCE_DATE_EPOCH in ''|*[!0-9]*) die 'SOURCE_DATE_EPOCH must be an unsigned integer' ;; esac
export SOURCE_DATE_EPOCH
mkdir -p "$TMPDIR"
out_parent=$(dirname -- "$out")
out_name=$(basename -- "$out")
mkdir -p "$out_parent"
out_parent=$(CDPATH='' cd -- "$out_parent" && pwd -P)
out="$out_parent/$out_name"
[ ! -L "$out" ] || die 'output must not be a symlink'
if [ -e "$out" ]; then
    [ -d "$out" ] && [ -z "$(find "$out" -mindepth 1 -maxdepth 1 -print -quit)" ] || die 'output directory must be empty'
fi
publish_stage=$(mktemp -d "$out_parent/.openreflux-release.XXXXXX")
work=$(mktemp -d "$TMPDIR/openreflux-release.XXXXXX")
cleanup() { rm -rf "$work"; [ -z "$publish_stage" ] || rm -rf "$publish_stage"; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
: > "$work/artifacts"

# Audit names before extraction. Reject traversal, links, special files, and
# game data, including names containing whitespace (not used by this project).
audit_archive() {
    archive=$1 prefix=$2
    tar -tf "$archive" > "$work/members"
    awk -v prefix="$prefix/" '
        {
            name = $0
            if (index(name, prefix) != 1 || name ~ /[[:space:]\\]/ ||
                name ~ /(^|\/)\.\.?($|\/)/ || name ~ /\/\//) {
                print "unsafe archive member: " name > "/dev/stderr"; bad = 1
            }
            lower = tolower(name)
            if (lower ~ /\.(pak|ucas|utoc|uasset|uexp|usmap|mp4|h264|ivf|mkv|webm|avi|bik|wav|mp3|ogg|flac|png|jpg|jpeg|bmp|dds|tga|sav|exe|dll|zip|7z|rar)\/?$/) {
                print "forbidden archive member: " name > "/dev/stderr"; bad = 1
            }
        }
        END { exit bad }
    ' "$work/members" || die "archive audit failed: $archive"
    tar -tvf "$archive" > "$work/types"
    awk 'substr($0,1,1) != "-" && substr($0,1,1) != "d" { bad=1 }
         END { exit bad }' "$work/types" || die "links or special files in $archive"
}
archive_tree() {
    # Materialize tar first so POSIX sh observes tar failures without pipefail.
    (cd "$1" && tar --sort=name --format=gnu --owner=0 --group=0 \
        --numeric-owner --mtime="@$SOURCE_DATE_EPOCH" -cf - "$2") > "$work/deterministic.tar"
    gzip -9n < "$work/deterministic.tar" > "$3"
}

if [ "$source_only" -eq 0 ]; then
    bdir="$root/build/${arch}_rel"
    engine=${engine:-$bdir/openreflux}
    arch_pat=x86-64
    [ "$arch" != aarch64 ] || arch_pat=aarch64
    [ -f "$engine" ] && [ -x "$engine" ] || die "missing executable: $engine"
    description=$(file -b -- "$engine")
    case $description in *ELF*64-bit*"$arch_pat"*) ;; *) die "$engine is not a 64-bit $arch ELF" ;; esac
    strip_tool='strip'
    if [ "$arch" = aarch64 ] && [ "$host" != aarch64 ]; then
        strip_tool=aarch64-linux-gnu-strip
    elif [ "$arch" = x86_64 ] && [ "$host" != x86_64 ]; then
        strip_tool=x86_64-linux-gnu-strip
    fi
    command -v "$strip_tool" >/dev/null 2>&1 || die "required strip tool missing: $strip_tool"
    pkg="openreflux-$ver-linux-$arch"
    stage="$work/binary"
    p="$stage/$pkg"
    mkdir -p "$p/bin"
    for doc in LICENSE README.md LEGAL.md THIRD_PARTY.md CHANGELOG.md CREDITS.md; do
        install -m 644 "$root/$doc" "$p/$doc"
    done
    printf '%s linux-%s\n' "$ver" "$arch" > "$p/VERSION"
    chmod 644 "$p/VERSION"
    install -m 755 "$root/packaging/linux/install" "$p/install"
    install -m 755 "$engine" "$p/bin/openreflux"
    "$strip_tool" "$p/bin/openreflux"
    chmod 755 "$stage" "$p" "$p/bin"
    tb="$work/$pkg.tar.gz"
    archive_tree "$stage" "$pkg" "$tb"
    audit_archive "$tb" "$pkg"
    {
        printf '%s/\n%s/bin/\n' "$pkg" "$pkg"
        for member in LICENSE README.md LEGAL.md THIRD_PARTY.md CHANGELOG.md CREDITS.md VERSION install bin/openreflux; do
            printf '%s/%s\n' "$pkg" "$member"
        done
    } | sort > "$work/expected"
    sort "$work/members" > "$work/actual"
    cmp -s "$work/expected" "$work/actual" || die 'binary archive does not match exact allowlist'
    printf '%s\n' "$pkg.tar.gz" >> "$work/artifacts"
    if [ "$no_run" -eq 0 ]; then
        sh "$root/tools/make-run.sh" "$tb" "$work/$pkg.run"
        printf '%s\n' "$pkg.run" >> "$work/artifacts"
    fi
fi

if [ "$with_source" -eq 1 ]; then
    srcpkg="openreflux-$ver-src"
    git -C "$root" archive --format=tar --prefix="$srcpkg/" HEAD > "$work/source.tar"
    audit_archive "$work/source.tar" "$srcpkg"
    tar -xOf "$work/source.tar" "$srcpkg/CLEAN_ROOM.md" > "$work/source-marker"
    grep -qx 'OPENREFLUX_CLEAN_ROOM_SOURCE' "$work/source-marker" || die 'committed source clean-room marker missing'
    mkdir -p "$work/source"
    tar -xf "$work/source.tar" -C "$work/source"
    archive_tree "$work/source" "$srcpkg" "$work/$srcpkg.tar.gz"
    audit_archive "$work/$srcpkg.tar.gz" "$srcpkg"
    printf '%s\n' "$srcpkg.tar.gz" >> "$work/artifacts"
fi

# Prepare the complete release on the destination filesystem before publication.
while IFS= read -r artifact; do
    install -m 644 "$work/$artifact" "$publish_stage/$artifact"
    case $artifact in *.run) chmod 755 "$publish_stage/$artifact" ;; esac
done < "$work/artifacts"
sums_name="openreflux-$ver-SHA256SUMS-$arch.txt"
[ "$source_only" -eq 0 ] || sums_name="openreflux-$ver-SHA256SUMS-src.txt"
while IFS= read -r artifact; do
    (cd "$publish_stage" && sha256sum "$artifact")
done < "$work/artifacts" > "$publish_stage/$sums_name"
chmod 755 "$publish_stage"
mv -T -- "$publish_stage" "$out" || die 'could not publish release directory'
publish_stage=
cat "$out/$sums_name"
