Install with [Homebrew](https://brew.sh), choosing your build:

```bash
# x86_64 build (Arm64.dmg): x86_64 Wine under Rosetta 2
brew install --cask metalsharp/tap/metalsharp-x86_64
```

```bash
# FEX build (Arm64-FEX.dmg): arm64 Wine with FEX
brew install --cask metalsharp/tap/metalsharp-fex
```

Or let Homebrew pick the build your Mac already uses (x86_64 on a Mac that never had MetalSharp):

```bash
brew install --cask metalsharp/tap/metalsharp
```

Update with Homebrew, keeping the build you have:

```bash
brew upgrade --cask --greedy
```

Or install a specific version (1.0.0 and newer), in either build:

```bash
brew install --cask metalsharp/tap/metalsharp@1.11.0
```

```bash
brew install --cask metalsharp/tap/metalsharp-fex@1.11.0
```

These are all the same `MetalSharp.app`, so install one of them; to change build, `brew uninstall --cask` the one you have and install the other. You can also download either DMG from [Releases](https://github.com/metalsharp/MetalSharp/releases/latest).
