#!/usr/bin/env python3
"""Validate the DMG build/publish contract without building a DMG."""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def fail(message: str) -> None:
    print(f"DMG workflow check failed: {message}", file=sys.stderr)
    sys.exit(1)


def read(path: str) -> str:
    full = ROOT / path
    if not full.exists():
        fail(f"missing required file: {path}")
    return full.read_text()


def manifest_assets() -> list[str]:
    assets: list[str] = []
    for line in read("tools/bundles/asset-manifest.tsv").splitlines():
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        if len(fields) < 3:
            fail(f"invalid manifest row: {line}")
        asset, _root, platforms = fields[:3]
        if "mac" in platforms.split(","):
            assets.append(asset)
    if not assets:
        fail("bundle manifest has no mac assets")
    return assets


def check_package_resources(assets: list[str]) -> None:
    """Both builds carry the backend, host runtime, updater and their Wine app, and no runtime archives."""
    packaging = read("app-gpui/package-local-preview.sh")
    for needle in [
        "app/src-c/build/metalsharp-backend\" \"$CONTENTS/Resources/runtime/metalsharp-backend",
        "$FEX_BACKEND_BUILD_DIR/metalsharp-backend\" \"$CONTENTS/Resources/runtime/metalsharp-backend",
        "app/native/host\" \"$CONTENTS/Resources/runtime/host",
        "app/updater\" \"$CONTENTS/Resources/scripts/tools/",
        "configs\" \"$CONTENTS/Resources/",
        'WINE_APP_NAME="MetalSharp-Wine.app"',
        'WINE_APP_NAME="MetalSharp-Wine-x86_64.app"',
        'WINE_APP_SOURCE="${METALSHARP_WINE_APP:-}"',
        'WINE_APP_SOURCE="$METALSHARP_WINE_X86_64_APP"',
        'ditto "$WINE_APP_SOURCE" "$CONTENTS/Resources/$WINE_APP_NAME"',
        'no longer matches its source signature',
    ]:
        if needle not in packaging:
            fail(f"GPUI packaging no longer stages {needle}")
    for forbidden in ["Resources/bundles", "METALSHARP_GPUI_REQUIRE_BUNDLES", "METALSHARP_GPUI_BUNDLE_SOURCE", *assets]:
        if forbidden in packaging:
            fail(f"GPUI packaging must not carry runtime archives: {forbidden}")

    release_package = read("app-gpui/package-app.sh")
    for needle in [
        'METALSHARP_GPUI_APP_BUNDLE_NAME="MetalSharp.app"',
        'METALSHARP_GPUI_APP_BUNDLE_ID="com.metalsharp.app"',
        'METALSHARP_GPUI_APP_EXECUTABLE="MetalSharp"',
        "METALSHARP_GPUI_CARGO_PROFILE=release",
        "METALSHARP_GPUI_PACKAGE_BACKEND=1",
        "CMakeLists.txt",
    ]:
        if needle not in release_package:
            fail(f"app-gpui/package-app.sh lost release identity/contract: {needle}")


def check_dmg_verifiers() -> None:
    for path, wine_app, variant in [
        ("tools/dmg/verify-x86_64-dmg.sh", "MetalSharp-Wine-x86_64.app", "regular"),
        ("tools/dmg/verify-fex-dmg.sh", "MetalSharp-Wine.app", "fex"),
    ]:
        verifier = read(path)
        for needle in [
            "Contents/Resources",
            "runtime/metalsharp-backend",
            "runtime/host/manifest.json",
            "scripts/tools/updater/update.sh",
            f'WINE_APP="$RESOURCES/{wine_app}"',
            f'[ "$(plist "$INFO" MetalSharpVariant)" = "{variant}" ]',
            'codesign --verify --deep --strict --verbose=2 "$WINE_APP"',
            "Authority=Developer ID Application",
            "CDHash",
            "$RESOURCES/bundles",
            "'*.tar.zst'",
        ]:
            if needle not in verifier:
                fail(f"{path} no longer checks {needle}")
    fex = read("tools/dmg/verify-fex-dmg.sh")
    for needle in ["configs/mtsp-rules-fex.toml", "com.apple.developer.cross-architecture-support", "embedded.provisionprofile"]:
        if needle not in fex:
            fail(f"tools/dmg/verify-fex-dmg.sh no longer checks {needle}")
    local_dmg = read("tools/dmg/build-dmg.sh")
    for needle in ["app-gpui/package-app.sh", "package-gpui-dmg.sh", "verify-x86_64-dmg.sh", "verify-fex-dmg.sh"]:
        if needle not in local_dmg:
            fail(f"tools/dmg/build-dmg.sh no longer runs {needle}")


def check_updater_handoff() -> None:
    updater = read("app/updater/update.sh")
    for needle in ["hdiutil", "attach", "-mountpoint", "metalsharp-update-mount", "detach_mount"]:
        if needle not in updater:
            fail("app/updater/update.sh no longer mounts the downloaded DMG on a private update mount point before install")

    bridge = read("app-gpui/src/updater_bridge.rs")
    controller = read("app-gpui/src/ui_live.rs")
    if 'running == "regular" && variant == "regular"' not in bridge or 'vec!["--recover".into()]' not in bridge:
        fail("stable in-app updates of the regular build must hand off to update.sh --recover")
    for needle in ['"--dmg".into()', '"--variant".into()', '"--target-version".into()']:
        if needle not in bridge:
            fail("updates that switch or involve the FEX build must install the downloaded DMG explicitly")
    if '"--app-pid".into()' not in bridge:
        fail("FEX in-app updates must pass the MetalSharp PID to the updater")
    if "updater_bridge::spawn_install(" not in controller or "&path, pid, &target, variant," not in controller:
        fail("the selected update variant must reach the updater handoff")


def check_bundle_scripts() -> None:
    """The bundles release feeds the D3D12 developer SDK only (release.yml's developer-sdk job)."""
    create_bundles = read("tools/dmg/create-bundles.sh")
    for needle in [
        "tools/bundles/verify-bundles.sh",
        "--bundle-dir \"$BUNDLE_DIR\" \"$asset\"",
        "Refreshing stale bundle",
        "metalsharp-bundle-manifest.tsv",
        "REMOTE_MANIFEST",
        "asset_matches_release_manifest",
        "Downloaded bundle does not match release manifest",
        "metalsharp/MetalSharp",
    ]:
        if needle not in create_bundles:
            fail(f"create-bundles.sh no longer performs {needle}")


def check_workflows() -> None:
    pr = read(".github/workflows/pr-ci.yml")
    main = read(".github/workflows/ci.yml")
    release = read(".github/workflows/release.yml")

    if "DMG Workflow CI" not in pr:
        fail("PR CI must keep a lightweight DMG Workflow CI job")
    for forbidden in ["electron-builder --mac dmg", "Verify mounted DMG runtime assets"]:
        if forbidden in pr:
            fail(f"PR CI should not run the full DMG build path: {forbidden}")

    for required in ["Shell CI", "C/C++/Obj-C CI", "DMG Workflow CI"]:
        if required not in main:
            fail(f"main CI missing validation job: {required}")
    for workflow_name, workflow in [("PR CI", pr), ("main CI", main)]:
        if "python3 -m unittest tools.dmg.tests.test_sign_notarize_dmg -v" not in workflow:
            fail(f"{workflow_name} must run the offline DMG signing pipeline tests")
    for forbidden in [
        "Verify Developer SDK Bundle",
        "Build DMG",
        "Package DMG",
        "Verify DMG runtime assets",
        "metalsharp-build-artifacts",
    ]:
        if forbidden in main:
            fail(f"main CI should not run the full DMG build path: {forbidden}")
    if "group: metalsharp-developer-sdk-bundles" in main:
        fail("main CI verifier must not share the release SDK publish concurrency group")

    for required in [
        "Publish Developer SDK Bundle",
        "Publish developer SDK package",
        "Publish developer SDK bundle",
        "Build DMG",
        "Sign and notarize distributable DMG",
        "Check Apple signing credentials",
        "Verify Apple notarization",
        "Mark unsigned DMG",
        "Create GitHub Release",
        "Record release identity",
        "RELEASE-TAG.txt",
        "METALSHARP_BUNDLE_REPO: ${{ github.repository }}",
        "Package GPUI app",
        "app-gpui/package-app.sh",
        'METALSHARP_GPUI_SIGN_IDENTITY="${APPLE_SIGNING_IDENTITY:--}"',
        "tools/dmg/package-gpui-dmg.sh app-gpui/target/MetalSharp.app dist/gpui",
        # the x86_64 DMG carries MetalSharp-Wine-x86_64.app from MetalSharp Wine's release, no runtime bundles
        "METALSHARP_WINE_REPO: metalsharp/MetalSharp-Wine",
        'ZIP="MetalSharp-Wine-${METALSHARP_WINE_TAG#v}-x86_64.zip"',
        'echo "METALSHARP_WINE_X86_64_APP=$WINE_APP" >> "$GITHUB_ENV"',
        'tools/dmg/verify-x86_64-dmg.sh dist/gpui/MetalSharp-*-arm64.dmg "$METALSHARP_WINE_X86_64_APP"',
    ]:
        if required not in release:
            fail(f"release workflow missing publish step: {required}")
    for required in [
        "tools/dmg/check-apple-signing-readiness.sh",
        "steps.apple-signing.outputs.ready == 'true'",
        "DMG-SIGNING.txt",
    ]:
        if required not in release:
            fail(f"release workflow missing signing fallback contract: {required}")

    for required in [
        # the FEX DMG carries MetalSharp-Wine.app from the same release
        'ZIP="MetalSharp-Wine-${METALSHARP_WINE_TAG#v}-arm64.zip"',
        'echo "METALSHARP_WINE_APP=$WINE_APP" >> "$GITHUB_ENV"',
        "METALSHARP_VARIANT: fex",
        "tools/dmg/package-gpui-dmg.sh app-gpui/target/MetalSharp.app dist/gpui-fex",
        'tools/dmg/verify-fex-dmg.sh dist/gpui-fex/MetalSharp-*-arm64-FEX.dmg "$METALSHARP_WINE_APP"',
    ]:
        if required not in release:
            fail(f"release workflow missing FEX publish step: {required}")

    # both DMG jobs: everything between the developer-sdk job and the release job
    dmg_job = release.split("\n  build:\n", 1)[1].split("\n  release:\n", 1)[0]
    for excluded in [
        "metalsharp-d3d12-developer-sdk.tar.zst",
        "tools/dmg/create-bundles.sh",
        "tools/bundles/verify-bundles.sh",
        "metalsharp-bundle-manifest.tsv",
        "METALSHARP_GPUI_REQUIRE_BUNDLES",
    ]:
        if excluded in dmg_job:
            fail(f"DMG release job must not package or check excluded bundle: {excluded}")
    if "METALSHARP_UNSIGNED_DMG=1" not in read("tools/dmg/check-apple-signing-readiness.sh"):
        fail("unsigned DMG fallback must mark the build as unsigned")
    for forbidden in ["electron-builder", "npm ", "setup-node", "app/package.json", "dist/electron"]:
        if forbidden in release:
            fail(f"release workflow must not use the retired Electron toolchain: {forbidden}")
    signing_preparation = read("tools/dmg/prepare-apple-signing.sh")
    if "APPLE_SIGNING_IDENTITY=$APPLE_SIGNING_IDENTITY" not in signing_preparation:
        fail("Apple signing preparation must export the Developer ID identity for DMG signing")
    # The app is signed during packaging; only the finished DMG is notarized.
    if not (release.index("Package GPUI app") < release.index("Package DMG") < release.index("Sign and notarize distributable DMG")):
        fail("release must package and sign the app, build the DMG, then notarize the DMG")
    signing_script = read("tools/dmg/sign-notarize-dmg.sh")
    for required in [
        "codesign --force --sign",
        "-i com.metalsharp.app.dmg",
        "notarytool submit",
        "--wait",
        "--output-format json",
        'notary_status" != "Accepted"',
        "xcrun notarytool log",
        "xcrun stapler staple",
        "xcrun stapler validate",
    ]:
        if required not in signing_script:
            fail(f"DMG signing pipeline missing required operation: {required}")
    if release.index("Sign and notarize distributable DMG") > release.index("Verify Apple notarization"):
        fail("the completed DMG must be signed and notarized before notarization verification")
    packaging = read("app-gpui/package-local-preview.sh")
    for required in [
        'SIGN_IDENTITY="${METALSHARP_GPUI_SIGN_IDENTITY:--}"',
        "codesign --force --deep --sign -",
        "--options runtime",
        "--timestamp",
        "--entitlements",
        "tools/dmg/entitlements.mac.plist",
        "codesign --verify --deep --strict",
    ]:
        if required not in packaging:
            fail(f"GPUI packaging missing signing/hardening contract: {required}")
    entitlements = read("tools/dmg/entitlements.mac.plist")
    for key in [
        "com.apple.security.cs.allow-jit",
        "com.apple.security.cs.allow-unsigned-executable-memory",
        "com.apple.security.cs.disable-library-validation",
        "com.apple.security.cs.allow-dyld-environment-variables",
    ]:
        if key not in entitlements:
            fail(f"release entitlements missing {key}")
    # Wine's capture runs under MetalSharp's TCC identity (the app and the
    # MetalSharp Steam helper). Without a microphone usage string macOS denies
    # input silently and never prompts, so in-game voice chat records silence.
    if "com.apple.security.device.audio-input" not in entitlements:
        fail("release entitlements missing com.apple.security.device.audio-input")
    if packaging.count("<key>NSMicrophoneUsageDescription</key>") < 2:
        fail("GPUI packaging must declare NSMicrophoneUsageDescription in MetalSharp.app and MetalSharp Steam.app")
    dmg_builder = read("tools/dmg/package-gpui-dmg.sh")
    for required in ["com.metalsharp.app", "MetalSharp-$VERSION-arm64.dmg", "/Applications", "hdiutil create", "hdiutil verify"]:
        if required not in dmg_builder:
            fail(f"GPUI DMG builder missing {required}")
    if (ROOT / ".github/workflows/virustotal-release.yml").exists():
        fail("VirusTotal release workflow must be removed")
    if (ROOT / "tools/ci/virustotal-release.py").exists():
        fail("VirusTotal release scanner must be removed")
    for workflow_name, workflow in [("PR CI", pr), ("main CI", main)]:
        if "virustotal" in workflow.lower():
            fail(f"{workflow_name} must not run VirusTotal checks")

    notarization = read("tools/dmg/verify-notarization.sh")
    for required in [
        "Authority=Developer ID Application",
        'xcrun stapler validate "$dmg"',
        'codesign --verify --verbose=4 "$dmg"',
        "hdiutil verify",
        "spctl -a -vvv --type open",
    ]:
        if required not in notarization:
            fail(f"notarization verifier missing hardening check: {required}")


def main() -> int:
    assets = manifest_assets()
    check_package_resources(assets)
    check_dmg_verifiers()
    check_updater_handoff()
    check_bundle_scripts()
    check_workflows()
    print("DMG workflow contract verified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
