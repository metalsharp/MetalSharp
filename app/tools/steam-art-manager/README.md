# Steam Art Manager

`Steam Art Manager.app` is [Tormak9970/Steam-Art-Manager](https://github.com/Tormak9970/Steam-Art-Manager) built for
macOS arm64. Upstream supports Windows and Linux only; `macos.patch` adds what macOS needs: the native Steam's folder as
the default, no start menu tiles, and no attempt to start a Windows Steam that lives in a Wine prefix.

This copy is upstream v3.32.0 (`3b45d317`) with `macos.patch`. From v3.32.0, Steam Art Manager reads the app list that
newer Steam clients keep as `appcache/appinfo/appinfo_NN.vdf`; older copies panicked when `appcache/appinfo.vdf` was gone.

## Rebuild

Needs Rust, Bun and Xcode's command line tools.

```sh
git clone https://github.com/Tormak9970/Steam-Art-Manager.git && cd Steam-Art-Manager
git checkout 3b45d317
git apply /path/to/MetalSharp/app/tools/steam-art-manager/macos.patch
bun install
bun run tauri build --bundles app -c '{"bundle":{"createUpdaterArtifacts":false}}'
```

Copy `target/release/bundle/macos/Steam Art Manager.app` here and sign it ad hoc (`codesign --force --sign -`); the
MetalSharp package signs it again with the release identity.
