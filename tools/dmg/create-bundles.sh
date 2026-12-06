#!/bin/bash
# Download the bundles release's runtime archives into app/bundles, check each against the release's manifest and
# tools/bundles/verify-bundles.sh, and copy them with a metalsharp-bundle-manifest.tsv into dist/bundles. The D3D12
# developer SDK (release.yml's developer-sdk job) is built from them; the apps do not carry them.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUNDLE_DIR="$PROJECT_ROOT/app/bundles"
OUT_DIR="$PROJECT_ROOT/dist/bundles"
RELEASE_TAG="${METALSHARP_BUNDLE_TAG:-bundles}"
REPO="${METALSHARP_BUNDLE_REPO:-metalsharp/MetalSharp}"
MANIFEST="$PROJECT_ROOT/tools/bundles/asset-manifest.tsv"
TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/metalsharp-create-bundles.XXXXXX")"
REMOTE_MANIFEST="$TMP_DIR/metalsharp-bundle-manifest.tsv"
trap 'rm -rf "$TMP_DIR"' EXIT

mkdir -p "$BUNDLE_DIR" "$OUT_DIR"
curl -fL --retry 3 -o "$REMOTE_MANIFEST" \
  "https://github.com/$REPO/releases/download/$RELEASE_TAG/metalsharp-bundle-manifest.tsv"

release_asset_info() {
  local asset="$1"
  awk -F '\t' -v asset="$asset" \
    '$1 == asset && $3 ~ /^[0-9a-f]{64}$/ && $4 ~ /^[0-9]+$/ { print $3 "\t" $4; exit }' \
    "$REMOTE_MANIFEST"
}

asset_matches_release_manifest() {
  local asset="$1"
  local path="$2"
  local info expected_sha expected_size actual_sha actual_size
  info="$(release_asset_info "$asset")"
  [ -n "$info" ] || return 1
  expected_sha="${info%%$'\t'*}"
  expected_size="${info#*$'\t'}"
  [ -s "$path" ] || return 1
  actual_sha="$(shasum -a 256 "$path" | awk '{print $1}')"
  actual_size="$(wc -c < "$path" | tr -d ' ')"
  [ "$actual_sha" = "$expected_sha" ] && [ "$actual_size" = "$expected_size" ]
}

download_asset() {
  local asset="$1"
  local dest="$2"
  local partial="$dest.part"
  if [ -z "$(release_asset_info "$asset")" ]; then
    echo "Release manifest is missing a valid row for: $asset" >&2
    return 1
  fi
  if [ -s "$dest" ] && asset_matches_release_manifest "$asset" "$dest" &&
     "$PROJECT_ROOT/tools/bundles/verify-bundles.sh" --bundle-dir "$BUNDLE_DIR" "$asset" >/dev/null 2>&1; then
    echo "SKIP bundle: $asset (matches release manifest)"
    return 0
  fi
  if [ -e "$dest" ]; then
    echo "Refreshing stale bundle: $asset"
  fi
  echo "Downloading bundle: $asset"
  rm -f "$partial"
  curl -fL --retry 3 -o "$partial" "https://github.com/$REPO/releases/download/$RELEASE_TAG/$asset"
  if ! asset_matches_release_manifest "$asset" "$partial"; then
    echo "Downloaded bundle does not match release manifest: $asset" >&2
    rm -f "$partial"
    return 1
  fi
  mv "$partial" "$dest"
}

while IFS=$'\t' read -r asset _root _platforms _notes; do
  case "$asset" in
    ""|\#*) continue ;;
  esac
  download_asset "$asset" "$BUNDLE_DIR/$asset"
done < "$MANIFEST"

VERIFY_ARGS=(--bundle-dir "$BUNDLE_DIR" --require mac)
while IFS=$'\t' read -r asset _root _platforms _notes; do
  case "$asset" in
    ""|\#*) continue ;;
  esac
  VERIFY_ARGS+=("$asset")
done < "$MANIFEST"
"$PROJECT_ROOT/tools/bundles/verify-bundles.sh" "${VERIFY_ARGS[@]}"

rm -f "$OUT_DIR"/metalsharp-*.tar.zst
while IFS=$'\t' read -r asset _root _platforms _notes; do
  case "$asset" in
    ""|\#*) continue ;;
  esac
  cp "$BUNDLE_DIR/$asset" "$OUT_DIR/$asset"
done < "$MANIFEST"

{
  printf 'asset\troot\tsha256\tsize\tnotes\n'
  while IFS=$'\t' read -r asset root _platforms notes; do
    case "$asset" in
      ""|\#*) continue ;;
    esac
    archive="$BUNDLE_DIR/$asset"
    hash="$(shasum -a 256 "$archive" | awk '{print $1}')"
    size="$(wc -c < "$archive" | tr -d ' ')"
    printf '%s\t%s\t%s\t%s\t%s\n' "$asset" "$root" "$hash" "$size" "$notes"
  done < "$MANIFEST"
} > "$OUT_DIR/metalsharp-bundle-manifest.tsv"

echo ""
echo "=== Split Bundle Summary ==="
ls -lh "$BUNDLE_DIR"/metalsharp-*.tar.zst
