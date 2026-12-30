#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

tests=(
  test-release-contract.sh
  test-engine-development-workflow.sh
  test-agent-skills.sh
  test-build-wine.sh
  test-build-bootstrap.sh
  test-media-toolchain.sh
  test-maplestory-patch-stack.sh
  test-maplestory-file-cache-patch.sh
  test-maplestory-io-ring-patch.sh
  test-maplestory-d3dmetal-launcher.sh
  test-cyder-cxcompatdb.sh
  test-cyder-minos-env.sh
  test-ntdll-frame-walk-patches.sh
  test-ntdll-mono-gs-last-error.sh
  test-pe-release-gate.sh
  test-strip-wine-install.sh
  test-sign-wine.sh
  test-sign-wine-preserve-developer-id.sh
  test-bundle-wine-dylibs-source.sh
  test-cyder-engine-version.sh
  test-engine-manifest.sh
  test-native-ddraw-path.sh
  test-winemac-style-masks.sh
  test-win32u-visible-rect.sh
  test-winemac-front-buffer.sh
  test-winemac-gl-profile.sh
  test-winemac-hidden-view-context.sh
  test-winemac-missing-order-anchor.sh
  test-winemac-ax-unminimize.sh
  test-winemac-cursor-position.sh
  test-winemac-gdi-client-view.sh
  test-winemac-surface-profile.sh
  test-winemac-gl-profile-runtime.sh
  test-win32u-flush-flags.sh
  test-win32u-context-bind-present.sh
  test-winemac-a6-patch.sh
  test-ntdll-frame-walk-guard.sh
  test-test-runtime-media.sh
  test-runtime-smoke.sh
  test-wineserver-poll-guard-patches.sh
  test-wineserver-exit-diagnostics.sh
  test-wineserver-fd-reselect-async-null-ops.sh
  test-wineserver-sock-rebind-async-fd.sh
  test-wineserver-async-terminate-null-fd.sh
  test-wineserver-free-async-queue-null-fd.sh
  test-wineserver-pipe-end-disconnect-null-fd.sh
  test-wineserver-add-completion-guard.sh
  test-wineserver-wake-up-hold-object.sh
  test-gamesir-platform-p1-patches.sh
  test-wined3d-gl-sm5-patch.sh
  test-ntdll-query-directory-object-trace.sh
  test-moltenvk-timeline-wait-poll.sh
  test-moltenvk-wait-poll-shim-tool.sh
  test-moltenvk-dual-variant-layout.sh
  test-moltenvk-1-4-source-and-capabilities.sh
  test-moltenvk-build-target.sh
  test-pack-graphics-payloads.sh
  test-graphics-release-pack.sh
  test-pack-engine-dxmt-gate.sh
  test-pack-minos-scan.sh
  test-pack-minos-scan-moltenvk-exempt.sh
  test-pack-weak-import-scan.sh
  test-minos-unavailable-funcs.sh
  test-wpcap-pcap-init-availability.sh
)

for test_file in "${tests[@]}"; do
  echo "==> $test_file"
  bash "$ROOT/tests/$test_file"
done

python3 "$ROOT/tests/test-graphics-signing.py"

python3 "$ROOT/tests/test-test-runtime-kit.py"

python3 "$ROOT/tests/test-dxmt-prefix-discovery.py"

python3 "$ROOT/tests/test-game-soak.py"

python3 "$ROOT/tests/test-pe-signing.py"
