#!/usr/bin/env bash
# Local release-style DMG: package the GPUI MetalSharp.app with its backend and
# its Wine app, wrap it in the distributable DMG and verify the payload.
# Ad-hoc signed unless METALSHARP_GPUI_SIGN_IDENTITY names a Developer ID
# Application identity.
#   x86_64 build: METALSHARP_WINE_X86_64_APP=/path/to/MetalSharp-Wine-x86_64.app
#   FEX build:    METALSHARP_VARIANT=fex METALSHARP_WINE_APP=/path/to/MetalSharp-Wine.app
# METALSHARP_X86_64_VERIFY_ALLOW_ADHOC=1 / METALSHARP_FEX_VERIFY_ALLOW_ADHOC=1
# let the verifier accept the ad-hoc signed app.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
OUT_DIR="${METALSHARP_DMG_OUT_DIR:-$PROJECT_DIR/dist/gpui}"

if [[ "$(uname)" != "Darwin" ]]; then
  echo "DMG creation requires macOS" >&2
  exit 1
fi
if [ "${METALSHARP_VARIANT:-regular}" != "fex" ] && [ -z "${METALSHARP_WINE_X86_64_APP:-}" ]; then
  echo "The x86_64 DMG needs METALSHARP_WINE_X86_64_APP set to a MetalSharp-Wine-x86_64.app" >&2
  exit 1
fi

"$PROJECT_DIR/app-gpui/package-app.sh"
"$SCRIPT_DIR/package-gpui-dmg.sh" "$PROJECT_DIR/app-gpui/target/MetalSharp.app" "$OUT_DIR"
if [ "${METALSHARP_VARIANT:-regular}" = "fex" ]; then
  for dmg in "$OUT_DIR"/MetalSharp-*-arm64-FEX.dmg; do
    "$SCRIPT_DIR/verify-fex-dmg.sh" "$dmg" "${METALSHARP_WINE_APP:-}"
  done
  exit 0
fi
for dmg in "$OUT_DIR"/MetalSharp-*-arm64.dmg; do
  case "$dmg" in *-arm64-FEX.dmg) continue ;; esac
  "$SCRIPT_DIR/verify-x86_64-dmg.sh" "$dmg" "$METALSHARP_WINE_X86_64_APP"
done
