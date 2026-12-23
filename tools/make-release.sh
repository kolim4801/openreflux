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
Usage: tools/make-release.sh --version VER [--arch x86_64|aarch64|win64|macos_arm64] [--win-deps DIR] [--engine BIN] [--out DIR] [--no-run] [--with-source] [--source-only]
  --arch ARCH           x86_64, aarch64, win64, or macos_arm64
  --win-deps DIR        Win64 dependency root (default: RFX_WIN64_DEPS)
  --engine BIN          Default: build/ARCH_rel/openreflux
  --out DIR             Default: build-release (relative to current directory)
  --no-run              Omit the self-extracting installer
  --with-source         Also package committed source from git HEAD
  --source-only         Package only committed source (no binaries required)
SOURCE_DATE_EPOCH defaults to the HEAD commit timestamp, or 0 without git.
Source changes must be committed before creating a source release.
HELP
}
ver='' arch='' engine='' out=build-release no_run=0 with_source=0 source_only=0 win_deps=${RFX_WIN64_DEPS:-}
while [ "$#" -gt 0 ]; do
    case $1 in
        --version|--arch|--engine|--out|--win-deps)
            [ "$#" -ge 2 ] && [ -n "$2" ] || die "missing value for $1"
            case $1 in
                --version) ver=$2 ;; --arch) arch=$2 ;;
                --engine) engine=$2 ;; --out) out=$2 ;; --win-deps) win_deps=$2 ;;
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
case $arch in x86_64|aarch64|win64|macos_arm64) ;; *) die "unsupported architecture: $arch" ;; esac
if [ "$arch" = win64 ]; then
    [ -n "$win_deps" ] && [ -d "$win_deps" ] || die 'win64 requires an existing dependency directory; set RFX_WIN64_DEPS or pass --win-deps DIR'
fi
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

package_win64() {
    engine=${engine:-$root/build/win64_rel/openreflux.exe}
    [ -f "$engine" ] || die "missing executable: $engine"
    file -b -- "$engine" | grep -Eq 'PE32\+.*x86-64' || die 'engine is not a Win64 executable'
    pkg="openreflux-$ver-win-x64"
    p="$work/binary/$pkg"
    mkdir -p "$p"
    install -m 644 "$engine" "$p/openreflux.exe"
    for doc in LICENSE README.md LEGAL.md THIRD_PARTY.md CHANGELOG.md CREDITS.md; do
        install -m 644 "$root/$doc" "$p/$doc"
    done
    install -m 644 "$root/packaging/windows/README_WINDOWS.txt" "$p/README_WINDOWS.txt"
    printf '%s win-x64\n' "$ver" > "$p/VERSION"
    install -m 644 "$win_deps/SDL3-3.4.22/x86_64-w64-mingw32/bin/SDL3.dll" "$p/"
    for dll in avcodec-62.dll avutil-60.dll swresample-6.dll; do
        install -m 644 "$win_deps/ffmpeg-win64/bin/$dll" "$p/"
    done
    for dll in zlib1.dll libwinpthread-1.dll; do
        install -m 644 "/usr/x86_64-w64-mingw32/lib/$dll" "$p/"
    done
    gcc_dll=/usr/lib/gcc/x86_64-w64-mingw32/14-posix/libgcc_s_seh-1.dll
    if [ -f "$gcc_dll" ]; then
        install -m 644 "$gcc_dll" "$p/"
    else
        command -v x86_64-w64-mingw32-objdump >/dev/null 2>&1 || die 'objdump required to check libgcc dependency'
        for binary in "$p"/*.exe "$p"/*.dll; do
            x86_64-w64-mingw32-objdump -p "$binary" > "$work/imports" || die "cannot inspect imports: $binary"
            if grep -qi 'DLL Name: libgcc_s_seh-1.dll' "$work/imports"; then
                die "missing required $gcc_dll"
            fi
        done
    fi
    # ZIP timestamps have two-second resolution and cannot precede 1980.
    zip_epoch=$SOURCE_DATE_EPOCH
    [ "$zip_epoch" -ge 315532800 ] || zip_epoch=315532800
    [ "$zip_epoch" -le 4354819198 ] || zip_epoch=4354819198
    find "$p" -exec touch -d "@$zip_epoch" {} +
    (cd "$work/binary" && find "$pkg" -type f | LC_ALL=C sort | TZ=UTC zip -X -q "$work/$pkg.zip" -@)
    unzip -Z -1 "$work/$pkg.zip" > "$work/members"
    awk -v prefix="$pkg/" '{ n=tolower($0); if (index($0,prefix)!=1 || $0 ~ /[[:space:]\\]/ || $0 ~ /(^|\/)\.\.?($|\/)/ || $0 ~ /\/\// || n ~ /\.(pak|ucas|utoc|uasset|uexp|usmap|mp4|h264|ivf|mkv|webm|avi|bik|wav|mp3|ogg|flac|png|jpg|jpeg|bmp|dds|tga|sav|zip|7z|rar)$/) bad=1 } END { exit bad }' "$work/members" || die 'Windows archive audit failed'
    for member in openreflux.exe VERSION README_WINDOWS.txt LICENSE README.md LEGAL.md THIRD_PARTY.md CHANGELOG.md CREDITS.md SDL3.dll avcodec-62.dll avutil-60.dll swresample-6.dll zlib1.dll libwinpthread-1.dll; do
        printf '%s/%s\n' "$pkg" "$member"
    done > "$work/expected"
    [ ! -f "$p/libgcc_s_seh-1.dll" ] || printf '%s/%s\n' "$pkg" libgcc_s_seh-1.dll >> "$work/expected"
    sort -o "$work/expected" "$work/expected"
    sort "$work/members" > "$work/actual"
    cmp -s "$work/expected" "$work/actual" || die 'Windows archive does not match exact allowlist'
    printf '%s\n' "$pkg.zip" >> "$work/artifacts"
}
package_macos() {
    engine=${engine:-$root/build/macos_arm64_rel/openreflux}
    [ -f "$engine" ] && [ -x "$engine" ] || die "missing executable: $engine"
    file -b -- "$engine" | grep -Eq 'Mach-O.*arm64' || die 'engine is not a macOS arm64 executable'
    pkg="openreflux-$ver-macos-arm64"
    stage="$work/binary"
    p="$stage/$pkg"
    mkdir -p "$p/bin"
    for doc in LICENSE README.md LEGAL.md THIRD_PARTY.md CHANGELOG.md CREDITS.md; do
        install -m 644 "$root/$doc" "$p/$doc"
    done
    install -m 644 "$root/packaging/macos/README_MACOS.txt" "$p/README_MACOS.txt"
    install -m 755 "$engine" "$p/bin/openreflux"
    printf '%s macos-arm64\n' "$ver" > "$p/VERSION"
    archive_tree "$stage" "$pkg" "$work/$pkg.tar.gz"
    audit_archive "$work/$pkg.tar.gz" "$pkg"
    {
        printf '%s/\n%s/bin/\n' "$pkg" "$pkg"
        for member in LICENSE README.md LEGAL.md THIRD_PARTY.md CHANGELOG.md CREDITS.md VERSION README_MACOS.txt bin/openreflux; do
            printf '%s/%s\n' "$pkg" "$member"
        done
    } | sort > "$work/expected"
    sort "$work/members" > "$work/actual"
    cmp -s "$work/expected" "$work/actual" || die 'macOS archive does not match exact allowlist'
    printf '%s\n' "$pkg.tar.gz" >> "$work/artifacts"
}

if [ "$source_only" -eq 0 ] && [ "$arch" = win64 ]; then
    package_win64
elif [ "$source_only" -eq 0 ] && [ "$arch" = macos_arm64 ]; then
    package_macos
elif [ "$source_only" -eq 0 ]; then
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
