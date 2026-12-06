#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"

# Separate bundle identity keeps this test build alongside the official app.
export METALSHARP_GPUI_APP_BUNDLE_NAME="MetalSharp-GPUI-Test.app"
export METALSHARP_GPUI_APP_DISPLAY_NAME="MetalSharp GPUI Test"
export METALSHARP_GPUI_APP_BUNDLE_ID="dev.metalsharp.gpui-test"
export METALSHARP_GPUI_APP_VERSION="${METALSHARP_GPUI_TEST_VERSION:-0.80.0}"
export METALSHARP_GPUI_APP_BUILD_VERSION="${METALSHARP_GPUI_TEST_BUILD_VERSION:-${METALSHARP_GPUI_APP_VERSION%%-*}}"
# Production behaviour: real ~/.metalsharp data home and backend socket ~/.metalsharp/run/backend.sock.
# METALSHARP_WINE_X86_64_APP (or METALSHARP_VARIANT=fex with METALSHARP_WINE_APP) makes it carry its Wine app;
# without one, setup downloads MetalSharp Wine.
export METALSHARP_GPUI_CARGO_PROFILE="${METALSHARP_GPUI_CARGO_PROFILE:-release}"
export METALSHARP_GPUI_PACKAGE_BACKEND=1

exec "$ROOT/app-gpui/package-local-preview.sh"
