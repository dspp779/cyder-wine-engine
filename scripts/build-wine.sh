#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DRY_RUN=0
BOOTSTRAP_BREW=0
INSTALL_DEPS=0
CONFIGURE_ONLY=0
PREPARE_ONLY=0
CX_VERSION="${CX_VERSION:-26}"
JOBS="$(sysctl -n hw.ncpu 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
VULKAN_MODE=without
VULKAN_SOURCE=homebrew
BUILD_TESTS=0
MAPLESTORY=0
VULKAN_SONAME_FALLBACK=0

run() {
  if [[ "$DRY_RUN" -eq 1 ]]; then
    printf '+'
    for arg in "$@"; do
      printf ' %q' "$arg"
    done
    printf '\n'
  else
    "$@"
  fi
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --dry-run) DRY_RUN=1 ;;
    --bootstrap-brew) BOOTSTRAP_BREW=1 ;;
    --install-deps) INSTALL_DEPS=1 ;;
    --configure-only) CONFIGURE_ONLY=1 ;;
    --prepare-only) PREPARE_ONLY=1 ;;
    --with-tests) BUILD_TESTS=1 ;;
    --maplestory) MAPLESTORY=1 ;;
    --vulkan-soname-fallback) VULKAN_SONAME_FALLBACK=1 ;;
    --cx)
      CX_VERSION="$2"
      shift
      ;;
    --jobs)
      JOBS="$2"
      shift
      ;;
    --with-vulkan)
      VULKAN_MODE=with
      ;;
    --without-vulkan)
      VULKAN_MODE=without
      ;;
    --vulkan-source)
      VULKAN_SOURCE="$2"
      shift
      ;;
    -h | --help)
      cat <<EOF
Usage: $(basename "$0") [options]

Build CrossOver Wine for macOS x86_64 (Rosetta).

Options:
  --cx 26         CrossOver release (default: 26)
  --prepare-only     Extract archives from tools/archives/ and exit
  --with-tests       Build Wine regression-test executables (off for runtime builds)
  --maplestory        Apply the production MapleStory compatibility stack (CX26 only;
                      D3DMetal-neutral; MoltenVK is only needed for DXVK runs)
  --bootstrap-brew   Install project-local x86_64 Homebrew
  --install-deps     Install build dependencies via .brew-x86
  --with-vulkan      Enable Vulkan (Wine configure autodetects MoltenVK)
  --without-vulkan   Disable Vulkan (Wine ./configure --without-vulkan)
  --vulkan-soname-fallback
                     Apply the optional CX26 no-Vulkan SONAME build fallback
  --vulkan-source SRC
                     With --with-vulkan: homebrew (default) or crossover
                     crossover: use install from build-graphics-stack.sh
  --configure-only   Run configure without make/install
  --jobs N           Parallel make jobs (default: CPU count)
  --dry-run          Print commands without executing
  -h, --help         Show this help

Vulkan examples:
  bash scripts/build-wine.sh --install-deps --without-vulkan
  bash scripts/build-wine.sh --install-deps --with-vulkan --vulkan-source homebrew
  bash scripts/build-graphics-stack.sh --cx 26 --install-deps && \\
    bash scripts/build-graphics-stack.sh --cx 26
  bash scripts/build-wine.sh --with-vulkan --vulkan-source crossover
  bash scripts/build-media-stack.sh --cx 26
EOF
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      exit 1
      ;;
  esac
  shift
done

case "$CX_VERSION" in
  25)
    echo "CX25 support was retired; this tree only builds CrossOver 26." >&2
    exit 1
    ;;
  26) ;;
  *)
    echo "Unknown --cx value: $CX_VERSION (expected 26)" >&2
    exit 1
    ;;
esac

case "$VULKAN_SOURCE" in
  homebrew | crossover) ;;
  *)
    echo "Unknown --vulkan-source: $VULKAN_SOURCE (expected homebrew or crossover)" >&2
    exit 1
    ;;
esac

if [[ "$VULKAN_MODE" == "without" && "$VULKAN_SOURCE" != "homebrew" ]]; then
  echo "--vulkan-source is only valid with --with-vulkan" >&2
  exit 1
fi

if [[ "$VULKAN_SONAME_FALLBACK" -eq 1 && "$VULKAN_MODE" != "without" ]]; then
  echo "--vulkan-soname-fallback requires --without-vulkan" >&2
  exit 1
fi

export CX_VERSION
source "$SCRIPT_DIR/env-x86_64.sh"

PREPARE_ARGS=(--cx "$CX_VERSION")
[[ "$DRY_RUN" -eq 1 ]] && PREPARE_ARGS+=(--dry-run)
"$SCRIPT_DIR/prepare-build-deps.sh" "${PREPARE_ARGS[@]}"


if [[ "$PREPARE_ONLY" -eq 1 ]]; then
  exit 0
fi

bootstrap_brew() {
  local repository="${HOMEBREW_REPOSITORY:-$HOMEBREW_PREFIX}"
  if [[ -x "$HOMEBREW_PREFIX/bin/brew" ]]; then
    if ! brew_x86_validate_install; then
      echo "No data removed. Inspect the installation, or choose a new HOMEBREW_PREFIX and HOMEBREW_REPOSITORY, then retry." >&2
      return 1
    fi
    echo "Homebrew already present at $HOMEBREW_PREFIX"
    return 0
  fi

  if [[ -e "$HOMEBREW_PREFIX" || -L "$HOMEBREW_PREFIX" ]]; then
    if [[ ! -d "$HOMEBREW_PREFIX" || -L "$HOMEBREW_PREFIX" ||
          -n "$(ls -A "$HOMEBREW_PREFIX")" ]]; then
      echo "Incomplete Homebrew prefix: $HOMEBREW_PREFIX" >&2
      echo "No data removed. Inspect and move it aside manually, or choose a new HOMEBREW_PREFIX, then retry --bootstrap-brew." >&2
      return 1
    fi
  fi

  if [[ "$repository" != "$HOMEBREW_PREFIX" ]]; then
    echo "Cannot bootstrap with HOMEBREW_REPOSITORY=$repository; set it to HOMEBREW_PREFIX=$HOMEBREW_PREFIX or use an existing complete installation. No data removed." >&2
    return 1
  fi

  # Homebrew's master tarball is a stub; a clone owns its Git metadata.
  if [[ "$DRY_RUN" -eq 1 ]]; then
    run git clone --depth 1 https://github.com/Homebrew/brew "$HOMEBREW_PREFIX"
    return 0
  fi
  mkdir -p "$(dirname "$HOMEBREW_PREFIX")"
  if ! git clone --depth 1 https://github.com/Homebrew/brew "$HOMEBREW_PREFIX"; then
    echo "Homebrew clone failed at $HOMEBREW_PREFIX; any remaining data was preserved. Inspect it before retrying, or choose a new HOMEBREW_PREFIX." >&2
    return 1
  fi
  if ! brew_x86_validate_install; then
    echo "Homebrew clone is incomplete at $HOMEBREW_PREFIX; data preserved for inspection." >&2
    return 1
  fi
  # A fresh clone already has current metadata; no hidden, best-effort update.
}

if [[ "$BOOTSTRAP_BREW" -eq 1 ]]; then
  bootstrap_brew
fi

if [[ "$INSTALL_DEPS" -eq 1 ]]; then
  if [[ "$DRY_RUN" -eq 0 ]] && ! brew_x86_validate_install; then
    echo "No data removed. Repair the existing installation or select a fresh prefix and run --bootstrap-brew first." >&2
    exit 1
  fi

  # Build tools may use bottles (host minos OK — not shipped in the engine).
  BUILD_TOOL_DEPS=(autoconf bison flex pkgconf)
  # Runtime libs are copied into lib/wine/x86_64-unix and must be ≤ product floor.
  RUNTIME_DEPS=(zlib bzip2 libpng freetype gettext libffi gnutls)
  if [[ "$MAPLESTORY" -eq 1 ]]; then
    BUILD_TOOL_DEPS+=(meson ninja)
    RUNTIME_DEPS+=(pcre2)
  fi
  if [[ "$VULKAN_MODE" == "with" ]]; then
    case "$VULKAN_SOURCE" in
      homebrew)
        # molten-vk bottles are not used for the CrossOver renderer path; still
        # build from source if someone explicitly selects Homebrew MoltenVK.
        RUNTIME_DEPS+=(molten-vk)
        BUILD_TOOL_DEPS+=(vulkan-headers)
        ;;
      crossover)
        BUILD_TOOL_DEPS+=(cmake python3)
        ;;
    esac
  fi
  run brew_x86 install "${BUILD_TOOL_DEPS[@]}"
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ brew_x86_install_runtime ${RUNTIME_DEPS[*]}"
  else
    brew_x86_install_runtime "${RUNTIME_DEPS[@]}"
  fi
  if [[ "$VULKAN_MODE" == "with" && "$VULKAN_SOURCE" == "crossover" ]]; then
    echo "CrossOver Vulkan: run build-graphics-stack.sh after deps (cmake/python3 installed)."
    echo "  bash scripts/build-graphics-stack.sh --cx $CX_VERSION"
  fi
fi

# Sanitize PATH so configure/make never pick /opt/homebrew (arm64) pkg-config/libs.
BUILD_PATH="$LLVM_MINGW/bin:$HOMEBREW_PREFIX/bin:/usr/bin:/bin:/usr/sbin:/sbin"
# keg-only formulae ship .pc under opt/*/lib/pkgconfig
PKG_PC_PATH="$HOMEBREW_PREFIX/lib/pkgconfig:${HOMEBREW_PREFIX}/opt/zlib/lib/pkgconfig:${HOMEBREW_PREFIX}/opt/bzip2/lib/pkgconfig"

require_moltenvk_homebrew() {
  local lib
  for lib in \
    "$HOMEBREW_PREFIX/opt/molten-vk/lib/libMoltenVK.dylib" \
    "$HOMEBREW_PREFIX/lib/libMoltenVK.dylib"; do
    if [[ -f "$lib" ]]; then
      return 0
    fi
  done
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ require libMoltenVK.dylib in $HOMEBREW_PREFIX"
    return 0
  fi
  echo "Missing x86_64 libMoltenVK.dylib in $HOMEBREW_PREFIX." >&2
  echo "Re-run: bash scripts/build-wine.sh --install-deps --with-vulkan --vulkan-source homebrew" >&2
  exit 1
}

require_moltenvk_crossover() {
  local lib="$GRAPHICS_INSTALL/lib/libMoltenVK.dylib"
  if [[ -f "$lib" ]]; then
    return 0
  fi
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ require $lib from build-graphics-stack.sh"
    return 0
  fi
  echo "Missing $lib" >&2
  echo "Install CrossOver.app MoltenVK (preferred) or build from sources:" >&2
  echo "  bash scripts/install-crossover-app-moltenvk.sh" >&2
  echo "  bash scripts/build-graphics-stack.sh --cx $CX_VERSION --install-deps" >&2
  echo "  bash scripts/build-graphics-stack.sh --cx $CX_VERSION" >&2
  exit 1
}

# Homebrew bzip2 is keg-only and may not install a .pc file; freetype2.pc needs it.
ensure_bzip2_pc() {
  local pc="$HOMEBREW_PREFIX/lib/pkgconfig/bzip2.pc"
  local prefix="$HOMEBREW_PREFIX/opt/bzip2"
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ ensure $pc"
    return 0
  fi
  if [[ -f "$pc" || -f "$prefix/lib/pkgconfig/bzip2.pc" ]]; then
    return 0
  fi
  if [[ ! -d "$prefix" ]]; then
    echo "Missing $prefix; re-run with --install-deps" >&2
    exit 1
  fi
  mkdir -p "$HOMEBREW_PREFIX/lib/pkgconfig"
  cat > "$pc" <<EOF
prefix=$prefix
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: bzip2
Description: bzip2 compression library
Version: 1.0.8
Libs: -L\${libdir} -lbz2
Cflags: -I\${includedir}
EOF
  echo "wrote $pc (homebrew bzip2 is keg-only without a .pc)"
}

require_x86_dep() {
  local pc="$1"
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ require pkg-config $pc via $HOMEBREW_PREFIX"
    return 0
  fi
  if [[ ! -x "$HOMEBREW_PREFIX/bin/pkg-config" ]]; then
    echo "Missing $HOMEBREW_PREFIX/bin/pkg-config; re-run with --install-deps" >&2
    exit 1
  fi
  if ! arch -x86_64 env PATH="$BUILD_PATH" PKG_CONFIG_PATH="$PKG_PC_PATH" \
      "$HOMEBREW_PREFIX/bin/pkg-config" --exists "$pc"; then
    echo "Missing x86_64 $pc in $HOMEBREW_PREFIX (not /opt/homebrew)." >&2
    arch -x86_64 env PATH="$BUILD_PATH" PKG_CONFIG_PATH="$PKG_PC_PATH" \
      "$HOMEBREW_PREFIX/bin/pkg-config" --exists --print-errors "$pc" 2>&1 || true
    echo "Re-run: bash scripts/build-wine.sh --install-deps" >&2
    exit 1
  fi
}

ensure_bzip2_pc
require_x86_dep freetype2
if [[ "$MAPLESTORY" -eq 1 ]]; then
  # RAW_AUDIO_PARSE is part of the MapleStory compatibility contract, but it
  # must remain backend-neutral. D3DMetal builds use no MoltenVK; they still
  # need the isolated GStreamer stack for winegstreamer.
  PKG_PC_PATH="$MEDIA_INSTALL/lib/pkgconfig:$PKG_PC_PATH"
  export LIBRARY_PATH="$MEDIA_INSTALL/lib:$HOMEBREW_PREFIX/opt/gettext/lib${LIBRARY_PATH:+:$LIBRARY_PATH}"
  for _gst_pc in gstreamer-1.0 gstreamer-base-1.0 gstreamer-video-1.0 gstreamer-audio-1.0 gstreamer-tag-1.0; do
    require_x86_dep "$_gst_pc"
  done
  unset _gst_pc
fi
CONFIGURE_VULKAN_FLAG=()
if [[ "$VULKAN_MODE" == "without" ]]; then
  CONFIGURE_VULKAN_FLAG=(--without-vulkan)
fi

VULKAN_LIB_PATHS=()
VULKAN_PKG_PC_PATH="$PKG_PC_PATH"

if [[ "$VULKAN_MODE" == "with" ]]; then
  case "$VULKAN_SOURCE" in
    homebrew)
      require_moltenvk_homebrew
      VULKAN_LIB_PATHS+=("$HOMEBREW_PREFIX/opt/molten-vk/lib" "$HOMEBREW_PREFIX/lib")
      if [[ -d "$HOMEBREW_PREFIX/opt/molten-vk/lib/pkgconfig" ]]; then
        VULKAN_PKG_PC_PATH="$HOMEBREW_PREFIX/opt/molten-vk/lib/pkgconfig:$VULKAN_PKG_PC_PATH"
      fi
      ;;
    crossover)
      require_moltenvk_crossover
      VULKAN_LIB_PATHS+=("$GRAPHICS_INSTALL/lib")
      ;;
  esac
fi

if [[ ${#VULKAN_LIB_PATHS[@]} -gt 0 ]]; then
  for _vulkan_lib in "${VULKAN_LIB_PATHS[@]}"; do
    PKG_PC_PATH="$_vulkan_lib/pkgconfig:$PKG_PC_PATH"
    export LIBRARY_PATH="${_vulkan_lib}${LIBRARY_PATH:+:$LIBRARY_PATH}"
  done
  unset _vulkan_lib
fi

run mkdir -p "$OGOM/install" "$WINE_SRC/build64"
# Dry-run only prints mkdir; still create dirs so subsequent cd works.
mkdir -p "$OGOM/install" "$WINE_SRC/build64"

cd "$WINE_SRC"

apply_cyder_patch() {
  local patch_file="$1"
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ patch -d $WINE_SRC -p1 < $patch_file"
    return 0
  fi
  if [[ "$(basename "$patch_file")" == "cyder-ntdll-native-ddraw-path.patch" ]] &&
     grep -Fq 'CYDER_NATIVE_DDRAW_PATH_V1' "$WINE_SRC/dlls/ntdll/loader.c" &&
     grep -Fq '        init_cyder_ddraw_path();' "$WINE_SRC/dlls/ntdll/loader.c" &&
     grep -Fq 'return find_dll_file( load_path, cyder_ddraw_path.Buffer' "$WINE_SRC/dlls/ntdll/loader.c"; then
    echo "Already applied: $(basename "$patch_file") (startup snapshot guard detected)"
    return 0
  fi
  if [[ "$(basename "$patch_file")" == "cyder-winemac-ax-unminimize.patch" ]] &&
     grep -Fq "Explicit AX unminimize uses Cocoa's restore path" "$WINE_SRC/dlls/winemac.drv/cocoa_window.m"; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
    return 0
  fi
  if [[ "$(basename "$patch_file")" == "cyder-winemac-missing-order-anchor.patch" ]] &&
     grep -Fq "Use Cocoa's back-to-front child" "$WINE_SRC/dlls/winemac.drv/cocoa_window.m"; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
    return 0
  fi
  # Later MapleStory patches change the same files, so the reverse check can fail.
  if [[ "$(basename "$patch_file")" == "cyder-ntdll-page-interpreter.patch" ]] &&
     grep -Fq 'init_cyder_page_interp();' "$WINE_SRC/dlls/ntdll/unix/loader.c"; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
    return 0
  fi
  if patch --forward --batch --dry-run -s -d "$WINE_SRC" -p1 < "$patch_file"; then
    patch --forward --batch -s -d "$WINE_SRC" -p1 < "$patch_file"
    echo "Applied $(basename "$patch_file")"
  # `patch --reverse --batch` may auto-detect a reversed patch and silently
  # apply it forward.  That turns a clean source tree into an obsolete-patch
  # tree while merely probing idempotence.  --forward disables that fallback
  # so the reverse probe is a true "already applied" check.
  elif patch --reverse --forward --batch --dry-run -s -d "$WINE_SRC" -p1 < "$patch_file"; then
    echo "Already applied: $(basename "$patch_file")"
  elif [[ "$(basename "$patch_file")" == "wine-11.1-rtlwalkframechain-null-function.patch" ]] &&
       grep -Fq 'if (!func) break;' "$WINE_SRC/dlls/ntdll/signal_x86_64.c" 2>/dev/null; then
    # The Cyder page-fault patch rewrites the surrounding block, so patch
    # cannot reverse-check this upstream hunk once both patches are present.
    # Detect the stable upstream guard directly for idempotent migrations.
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-poll-slot-guard.patch" ]] &&
       grep -Fq 'stale poll slot' "$WINE_SRC/server/fd.c" 2>/dev/null; then
    # exit-diagnostics rewrites the same diagnostic line, so reverse dry-run fails.
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-exit-diagnostics.patch" ]] &&
       grep -Fq 'wineserver_diag_printf' "$WINE_SRC/server/main.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-fd-reselect-async-null-ops.patch" ]] &&
       grep -Fq 'fd_reselect_async: missing ops' "$WINE_SRC/server/fd.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-sock-rebind-async-fd.patch" ]] &&
       grep -Fq 'cyder: sock_rebind_async_fds' "$WINE_SRC/server/sock.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-pipe-end-disconnect-null-fd.patch" ]] &&
       grep -Fq 'pipe_end_disconnect: null fd' "$WINE_SRC/server/named_pipe.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-async-terminate-null-fd.patch" ]] &&
       grep -Fq '!async->fd || !is_fd_overlapped' "$WINE_SRC/server/async.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-free-async-queue-null-fd.patch" ]] &&
       grep -Fq '!async->completion && async->fd' "$WINE_SRC/server/async.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-add-completion-guard.patch" ]] &&
       grep -Fq 'add_completion: invalid completion' "$WINE_SRC/server/completion.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-wake-up-hold-object.patch" ]] &&
       grep -Fq 'cyder: wake_up holds obj' "$WINE_SRC/server/thread.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-ntdll-query-directory-object-trace.patch" ]] &&
       grep -Fq 'cyder QDO' "$WINE_SRC/dlls/ntdll/unix/sync.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-ntdll-qdo-optnone-NtQueryDirectoryObject.patch" ]] &&
       grep -Fq 'cyder QDO optnone' "$WINE_SRC/dlls/ntdll/unix/sync.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "a6-final-same-view-backing-sync.patch" ]] &&
       grep -Fq 'macdrv_finalize_window_backing_sync' "$WINE_SRC/dlls/winemac.drv/cocoa_window.m" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-macos-timezone-bias.patch" ]] &&
       grep -Fq 'get_timezone_bias' "$WINE_SRC/server/fd.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wineserver-registry-fsync.patch" ]] &&
       grep -Fq 'fsync( fileno( f ) )' "$WINE_SRC/server/registry.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-winemac-gl-front-buffer-present.patch" ]] &&
       grep -Fq 'if (flags & GL_FLUSH_PRESENT)' "$WINE_SRC/dlls/winemac.drv/opengl.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-winemac-hide-ime-only-klid.patch" ]] &&
       grep -Fq 'leaks IME-only HKLs' "$WINE_SRC/dlls/winemac.drv/keyboard.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-kernelbase-disk-free-space-fallback.patch" ]] &&
       grep -Fq 'retry a real mapped volume instead of inventing free space' "$WINE_SRC/dlls/kernelbase/volume.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wined3d-gl-sm5-feature-level-11.patch" ]] &&
       grep -Fq 'CyderGLShaderModel5' "$WINE_SRC/dlls/wined3d/wined3d_main.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  elif [[ "$(basename "$patch_file")" == "cyder-wpcap-pcap-init-availability.patch" ]] &&
       grep -Fq 'pcap_init() is macOS 12.1+' "$WINE_SRC/dlls/wpcap/unixlib.c" 2>/dev/null; then
    echo "Already applied: $(basename "$patch_file") (guard detected)"
  else
    echo "Cannot apply required Wine patch: $patch_file" >&2
    exit 1
  fi
}

remove_obsolete_cyder_patch() {
  local patch_file="$1"
  local superseding_patch
  shift
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ remove obsolete patch if applied: $patch_file"
    for superseding_patch in "$@"; do
      echo "  superseded by: $superseding_patch"
    done
    return 0
  fi
  if patch --reverse --forward --batch --dry-run -s -d "$WINE_SRC" -p1 < "$patch_file"; then
    patch --reverse --forward --batch -s -d "$WINE_SRC" -p1 < "$patch_file"
    echo "Removed obsolete $(basename "$patch_file")"
  elif patch --forward --batch --dry-run -s -d "$WINE_SRC" -p1 < "$patch_file"; then
    return 0
  else
    for superseding_patch in "$@"; do
      if patch --reverse --forward --batch --dry-run -s -d "$WINE_SRC" -p1 < "$superseding_patch"; then
        echo "Obsolete patch already superseded: $(basename "$patch_file")"
        return 0
      fi
    done
    echo "Cannot determine obsolete Wine patch state: $patch_file" >&2
    exit 1
  fi
}

if [[ "$CX_VERSION" == "26" ]]; then
  # Unwind profiling before overlapping A6/present checks, then restore it below.
  # Verify every reverse hunk first: partial instrumentation must fail closed.
  if [[ "$DRY_RUN" -eq 0 ]] && { [[ -f "$WINE_SRC/dlls/winemac.drv/cyder_gl_profile.h" ]] ||
       grep -Fq 'cyder_gl_profile_record(' "$WINE_SRC/dlls/winemac.drv/opengl.c"; }; then
    patch --reverse --forward --batch --fuzz=0 --dry-run -s -d "$WINE_SRC" -p1 < "$OGOM/patches/cyder-winemac-gl-profile.patch" || {
      echo "Incomplete/incompatible GL profiling patch; restore a complete source tree" >&2; exit 1;
    }
    patch --reverse --forward --batch --fuzz=0 -s -d "$WINE_SRC" -p1 < "$OGOM/patches/cyder-winemac-gl-profile.patch"
  fi
  apply_cyder_patch "$OGOM/patches/a6-final-same-view-backing-sync.patch"
  if [[ "$VULKAN_SONAME_FALLBACK" -eq 1 ]]; then
    apply_cyder_patch "$OGOM/patches/w1-win32u-vulkan-soname.patch"
  fi
  remove_obsolete_cyder_patch \
    "$OGOM/patches/obsolete/cyder-ntdll-frame-walk-guard.patch" \
    "$OGOM/patches/cyder-ntdll-frame-walk-page-fault-guard.patch" \
    "$OGOM/patches/wine-11.1-rtlwalkframechain-null-function.patch"
  apply_cyder_patch "$OGOM/patches/wine-11.1-rtlwalkframechain-null-function.patch"
  apply_cyder_patch "$OGOM/patches/cyder-ntdll-frame-walk-page-fault-guard.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-sock-reselect-pseudo-fd.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-poll-slot-guard.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-exit-diagnostics.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-fd-reselect-async-null-ops.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-sock-rebind-async-fd.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-async-terminate-null-fd.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-free-async-queue-null-fd.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-pipe-end-disconnect-null-fd.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-add-completion-guard.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-wake-up-hold-object.patch"
  # QDO TRACE was temporary diagnosis (also a heisenbug bandage). Prefer narrow
  # optnone on NtQueryDirectoryObject for the grap-core leave-game livelock.
  remove_obsolete_cyder_patch \
    "$OGOM/patches/cyder-ntdll-query-directory-object-trace.patch" \
    "$OGOM/patches/cyder-ntdll-qdo-optnone-NtQueryDirectoryObject.patch"
  apply_cyder_patch "$OGOM/patches/cyder-ntdll-qdo-optnone-NtQueryDirectoryObject.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-macos-timezone-bias.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wineserver-registry-fsync.patch"
  apply_cyder_patch "$OGOM/patches/cyder-winemac-hide-ime-only-klid.patch"
  # Migrate the earlier diagnostic workaround back to upstream presentation.
  if [[ "$DRY_RUN" -eq 1 ]] || grep -Fq 'GL_FLUSH_PRESENT is not a buffer-swap request' "$WINE_SRC/dlls/winemac.drv/opengl.c"; then
    remove_obsolete_cyder_patch "$OGOM/patches/obsolete/cyder-winemac-gl-flush-no-buffer-swap.patch"
  fi
  apply_cyder_patch "$OGOM/patches/wine-win32u-preserve-flush-flags.patch"
  apply_cyder_patch "$OGOM/patches/wine-win32u-no-present-on-context-bind.patch"
  apply_cyder_patch "$OGOM/patches/cyder-winemac-gl-front-buffer-present.patch"
  apply_cyder_patch "$OGOM/patches/cyder-winemac-gl-profile.patch"
  apply_cyder_patch "$OGOM/patches/wine-winemac-hide-client-view-on-gdi-flush.patch"
  apply_cyder_patch "$OGOM/patches/cyder-winemac-reattach-hidden-gl-client-view.patch"
  apply_cyder_patch "$OGOM/patches/cyder-winemac-surface-profile.patch"
  apply_cyder_patch "$OGOM/patches/cyder-winemac-missing-order-anchor.patch"
  apply_cyder_patch "$OGOM/patches/cyder-winemac-ax-unminimize.patch"
  apply_cyder_patch "$OGOM/patches/cyder-kernelbase-disk-free-space-fallback.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wined3d-gl-sm5-feature-level-11.patch"
  apply_cyder_patch "$OGOM/patches/wine-winemac-initialize-style-masks.patch"
  apply_cyder_patch "$OGOM/patches/wine-win32u-full-client-visible-rect.patch"
  apply_cyder_patch "$OGOM/patches/cyder-ntdll-native-ddraw-path.patch"
  apply_cyder_patch "$OGOM/patches/cyder-ntdll-mono-gs-last-error.patch"
  apply_cyder_patch "$OGOM/patches/cyder-ntdll-page-interpreter.patch"
  apply_cyder_patch "$OGOM/patches/cyder-wpcap-pcap-init-availability.patch"

  apply_maplestory_patch() {
      local patch_name="$1"
      local marker_file="${2:-}"
      local marker="${3:-}"
      local patch_file="$OGOM/patches/$patch_name"
      [[ -f "$patch_file" ]] || {
        echo "Missing MapleStory patch: $patch_file" >&2
        exit 1
      }
      if [[ "$DRY_RUN" -eq 1 ]]; then
        echo "+ patch -d $WINE_SRC -p1 < $patch_file"
        return 0
      fi
      # Check a stable marker before asking patch to apply.  `patch --forward`
      # can return success while merely ignoring an already-applied hunk; that
      # is unsafe for patches which insert helpers near identical context.
      if [[ -n "$marker_file" && -n "$marker" && -f "$WINE_SRC/$marker_file" ]] &&
         grep -Fq "$marker" "$WINE_SRC/$marker_file"; then
        echo "Already applied: $patch_name (marker detected)"
      elif patch --forward --batch --dry-run -s -d "$WINE_SRC" -p1 < "$patch_file"; then
        patch --forward --batch -s -d "$WINE_SRC" -p1 < "$patch_file"
        echo "Applied $patch_name"
      elif patch --reverse --forward --batch --dry-run -s -d "$WINE_SRC" -p1 < "$patch_file"; then
        echo "Already applied: $patch_name"
      else
        echo "Cannot apply required MapleStory patch: $patch_file" >&2
        exit 1
      fi
  }

  # This preserves the upstream queue retry semantics and is safe for the
  # general CX26 message-wait path; it is not a MapleStory-only patch.
  apply_maplestory_patch "maplestory-cx26-message-wait-handoff.patch" \
    "dlls/win32u/message.c" "MapleStoryPort: preserve one driver wait result"
  # GE-Proton MapleStory launch fixes (Wine bugs 59926 / 59927): generic
  # Windows-contract behavior; applied for every CX26 build like message-wait.
  apply_maplestory_patch "maplestory-cx26-kernelbase-charprev-null.patch" \
    "dlls/kernelbase/string.c" "MapleStoryPort: CharPrev NULL start"
  apply_maplestory_patch "maplestory-cx26-win32u-spi-sticky-filter-keys.patch" \
    "dlls/win32u/sysparams.c" "MapleStoryPort: SPI sticky/filter success"

  if [[ "$MAPLESTORY" -eq 1 ]]; then

    # Keep the D3D11 shared-resource group together: CX25 bisect showed that
    # ClearView, shared textures, and texture-state handling are one contract.
    apply_maplestory_patch "maplestory-cx26-core.patch" \
      "dlls/wined3d/texture.c" "MapleStoryPort hack 23278"
    apply_maplestory_patch "maplestory-cx26-window-resizable-flag.patch" \
      "dlls/win32u/window.c" "MapleStoryPort: keep the main window's backend state non-resizable"
    apply_maplestory_patch "maplestory-cx26-tmp-module-name.patch" \
      "dlls/kernelbase/loader.c" "MapleStoryPort: recover the source DLL name"
    apply_maplestory_patch "maplestory-cx26-dbghelp-dwarf-guard.patch"
    apply_maplestory_patch "maplestory-cx26-d3d11-shared-texture-test.patch" \
      "dlls/d3d11/device.c" "Imported shared texture"
    apply_maplestory_patch "maplestory-cx26-d3dmetal-legacy-surface.patch" \
      "dlls/winemac.drv/d3dmetal.c" "CYDER_MAPLESTORY_LEGACY_D3DMETAL_SURFACE"
    apply_maplestory_patch "maplestory-cx26-plain-metal-layer.patch" \
      "dlls/winemac.drv/cocoa_window.m" "CYDER_MAPLESTORY_PLAIN_METAL_LAYER"
    apply_maplestory_patch "maplestory-cx26-d3d11-full-clear.patch"
    apply_maplestory_patch "maplestory-cx26-dxgi-shared-handle.patch" \
      "dlls/dxgi/dxgi_private.h" "DXGI producer side for winekmt_"
    apply_maplestory_patch "maplestory-cx26-texture-user-memory-reload.patch"
    apply_maplestory_patch "maplestory-cx26-blackxchg-foreground.patch" \
      "dlls/winemac.drv/cocoa_app.m" "BlackXchg.aes"
    apply_maplestory_patch "maplestory-cx26-fullscreen-restore.patch" \
      "dlls/win32u/ntuser_private.h" "MapleStory fullscreen restore guard"
    apply_maplestory_patch "maplestory-cx26-no-sched-yield.patch" \
      "dlls/ntdll/unix/sync.c" "if (is_maplestory_process()) return STATUS_NO_YIELD_PERFORMED;"
    apply_maplestory_patch "maplestory-cx26-file-cache-adaptive.patch" \
      "dlls/ntdll/unix/file.c" "CYDER_MAPLESTORY_FILE_CACHE_MIN_WINDOW"
    apply_maplestory_patch "maplestory-cx26-file-cache-capacity.patch" \
      "dlls/ntdll/unix/file.c" "CYDER_MAPLESTORY_FILE_CACHE_SLOTS 512"
    # Windows-style read-ahead for forward WZ scans with gaps; gated at run
    # time by CYDER_MAPLESTORY_READAHEAD (Cyder sets it with the WZ cache).
    apply_maplestory_patch "maplestory-cx26-wz-readahead.patch" \
      "dlls/ntdll/unix/file.c" "CYDER_MAPLESTORY_READAHEAD_CHUNK"
  fi
fi

# CrossOver tarball is not a git checkout; make_makefiles requires `git ls-files`.
# Regenerators are only needed when hacking the wine tree as a git worktree.
if [[ -e "$WINE_SRC/.git" || -n "${GIT_DIR:-}" ]]; then
  run ./tools/make_requests
  run ./tools/make_specfiles
  run ./tools/make_makefiles
  run arch -x86_64 env PATH="$BUILD_PATH" autoreconf -f
else
  echo "Non-git wine tree; skipping make_requests/make_specfiles/make_makefiles/autoreconf"
fi

cd "$WINE_SRC/build64"

# Bake -mmacosx-version-min into host CFLAGS so incremental `make` without an
# exported MACOSX_DEPLOYMENT_TARGET still cannot drift to the SDK default (15+).
CYDER_MIN_OS_TARGET="${MACOSX_DEPLOYMENT_TARGET:-10.15}"
CYDER_MIN_FLAG="${CYDER_MACOSX_VERSION_MIN_FLAG:--mmacosx-version-min=${CYDER_MIN_OS_TARGET}}"
CYDER_HOST_CFLAGS="${CFLAGS:--g -O2} ${CYDER_MIN_FLAG}"
CYDER_HOST_OBJCFLAGS="${OBJCFLAGS:--g -O2} ${CYDER_MIN_FLAG}"
CYDER_HOST_LDFLAGS="${LDFLAGS:-} ${CYDER_MIN_FLAG}"

CONFIGURE_CMD=(
  arch -x86_64 env
  PATH="$BUILD_PATH"
  BISON="$HOMEBREW_PREFIX/opt/bison/bin/bison"
  PKG_CONFIG="$HOMEBREW_PREFIX/bin/pkg-config"
  PKG_CONFIG_PATH="$VULKAN_PKG_PC_PATH"
  LIBRARY_PATH="${LIBRARY_PATH:-}"
  MACOSX_DEPLOYMENT_TARGET="$CYDER_MIN_OS_TARGET"
  CC="${CC:-/usr/bin/clang -arch x86_64}"
  OBJC="${OBJC:-/usr/bin/clang -arch x86_64}"
  CFLAGS="$CYDER_HOST_CFLAGS"
  OBJCFLAGS="$CYDER_HOST_OBJCFLAGS"
  LDFLAGS="$CYDER_HOST_LDFLAGS"
  ../configure
  -C
  --enable-win64
  --enable-archs=i386,x86_64
  --with-mingw=llvm-mingw
  --prefix="$WINE_INSTALL"
)
if [[ "$MAPLESTORY" -eq 1 ]]; then
  CONFIGURE_CMD+=(--with-gstreamer)
fi
if [[ "$BUILD_TESTS" -eq 0 ]]; then
  CONFIGURE_CMD+=(--disable-tests)
fi
if [[ ${#CONFIGURE_VULKAN_FLAG[@]} -gt 0 ]]; then
  CONFIGURE_CMD+=("${CONFIGURE_VULKAN_FLAG[@]}")
fi

# configure only checks that a function links. A newer SDK declares functions
# the floor lacks (pipe2 in SDK 27), so HAVE_PIPE2 got set and ntdll called a
# NULL weak import on macOS 15.8. Mark every such function as missing.
MINOS_UNAVAILABLE=""
if [[ -f "$WINE_SRC/configure.ac" ]]; then
  MINOS_UNAVAILABLE="$(python3 "$SCRIPT_DIR/minos-unavailable-funcs.py" \
    --floor "$CYDER_MIN_OS_TARGET" --cc "${CC:-/usr/bin/clang -arch x86_64}" \
    --configure-ac "$WINE_SRC/configure.ac")"
fi
while IFS=$'\t' read -r func introduced; do
  [[ -n "$func" ]] || continue
  echo "host minOS: $func needs macOS $introduced; configure override ac_cv_func_$func=no"
  CONFIGURE_CMD+=("ac_cv_func_$func=no")
done <<<"$MINOS_UNAVAILABLE"

echo "configure command:"
printf '  '
for arg in "${CONFIGURE_CMD[@]}"; do
  printf '%q ' "$arg"
done
printf '\n'
echo "host minOS: MACOSX_DEPLOYMENT_TARGET=$CYDER_MIN_OS_TARGET ($CYDER_MIN_FLAG)"

run "${CONFIGURE_CMD[@]}"

if [[ "$CONFIGURE_ONLY" -eq 0 ]]; then
  run arch -x86_64 env PATH="$BUILD_PATH" PKG_CONFIG_PATH="$VULKAN_PKG_PC_PATH" \
    LIBRARY_PATH="${LIBRARY_PATH:-}" MACOSX_DEPLOYMENT_TARGET="$CYDER_MIN_OS_TARGET" \
    CC="${CC:-/usr/bin/clang -arch x86_64}" OBJC="${OBJC:-/usr/bin/clang -arch x86_64}" \
    CFLAGS="$CYDER_HOST_CFLAGS" OBJCFLAGS="$CYDER_HOST_OBJCFLAGS" LDFLAGS="$CYDER_HOST_LDFLAGS" \
    make -j"$JOBS"
  run arch -x86_64 env PATH="$BUILD_PATH" PKG_CONFIG_PATH="$VULKAN_PKG_PC_PATH" \
    LIBRARY_PATH="${LIBRARY_PATH:-}" MACOSX_DEPLOYMENT_TARGET="$CYDER_MIN_OS_TARGET" \
    CC="${CC:-/usr/bin/clang -arch x86_64}" OBJC="${OBJC:-/usr/bin/clang -arch x86_64}" \
    CFLAGS="$CYDER_HOST_CFLAGS" OBJCFLAGS="$CYDER_HOST_OBJCFLAGS" LDFLAGS="$CYDER_HOST_LDFLAGS" \
    make install
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ $SCRIPT_DIR/build-cyder-page-interpreter.sh"
  else
    WINE_INSTALL="$WINE_INSTALL" "$SCRIPT_DIR/build-cyder-page-interpreter.sh"
  fi
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ $SCRIPT_DIR/build-cyder-cxcompatdb.sh"
  else
    WINE_SRC="$WINE_SRC" WINE_INSTALL="$WINE_INSTALL" \
      "$SCRIPT_DIR/build-cyder-cxcompatdb.sh"
  fi
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "+ GRAPHICS_INSTALL=${GRAPHICS_INSTALL:-} VULKAN_MODE=$VULKAN_MODE $SCRIPT_DIR/bundle-wine-dylibs.sh"
  else
    GRAPHICS_INSTALL="$GRAPHICS_INSTALL" MEDIA_INSTALL="$MEDIA_INSTALL" \
      VULKAN_MODE="$VULKAN_MODE" VULKAN_SOURCE="$VULKAN_SOURCE" \
      "$SCRIPT_DIR/bundle-wine-dylibs.sh" "$WINE_INSTALL"
  fi
  ENGINE_VERSION_LABEL="$(head -n 1 "$SCRIPT_DIR/../config/engine-version.txt" 2>/dev/null || true)"
  if [[ -n "$ENGINE_VERSION_LABEL" ]]; then
    if [[ "$DRY_RUN" -eq 1 ]]; then
      echo "+ write engine version: $WINE_INSTALL/version"
    else
      printf '%s\n' "$ENGINE_VERSION_LABEL" >"$WINE_INSTALL/version"
      echo "Wrote engine version: $WINE_INSTALL/version"
    fi
  fi
fi
