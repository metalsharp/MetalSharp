#!/bin/bash
# Builds the MetalSharp Process Manager telemetry helper into app/native/ so
# app packaging ships it at Resources/scripts/tools/native/. Produces a thin
# arm64 Mach-O (adhoc-signed at packaging time).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
SRC="$SCRIPT_DIR/metalsharp-process-manager-helper.cpp"
APP_NATIVE="$PROJECT_ROOT/app/native"

mkdir -p "$APP_NATIVE"

CXX="${CXX:-clang++}"
MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}"
CXXFLAGS="${CXXFLAGS:--O2 -std=c++17 -Wall -Wextra} -mmacosx-version-min=${MACOSX_DEPLOYMENT_TARGET}"
LDFLAGS="${LDFLAGS:--framework IOKit -framework CoreFoundation} -mmacosx-version-min=${MACOSX_DEPLOYMENT_TARGET}"

echo "Compiling metalsharp-process-manager-helper with $CXX ..."
"$CXX" $CXXFLAGS "$SRC" -o "$APP_NATIVE/metalsharp-process-manager-helper" $LDFLAGS

echo "Built: $APP_NATIVE/metalsharp-process-manager-helper"
