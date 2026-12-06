# Ubisoft Connect
**Updated:** 2026-12-06

How to install Ubisoft Connect in MetalSharp and play its games. For the other stores, see the [User Guide](user-guide.md#play-games-from-other-stores).

## Install Ubisoft Connect

1. Open the **Ubisoft** page in the sidebar.
2. Click **Install** in the header.
3. Pick where Ubisoft games go: this Mac or an external drive.
4. Follow Ubisoft's installer. Keep its default install location so MetalSharp can find Connect.

Ubisoft Connect runs in its own Wine prefix, `~/.metalsharp/prefix-ubisoft`.

## Start and stop Ubisoft Connect

- Click **Launch** in the header to start Connect.
- Click **Stop** in the header to stop it.

Connect itself runs on D3DMetal on the x86_64 runtime and on Mullion on the FEX runtime.

## Install a game

1. Start Ubisoft Connect and sign in.
2. Install a game.

New installs go to your `MetalSharp Ubisoft Games` folder on drive `Y:` by default.

| Where you chose to keep games | What `Y:` is in Connect |
| --- | --- |
| This Mac | The `MetalSharp Ubisoft Games` folder in `~/Games` |
| An external drive | The whole drive. The games folder is at its top. |
| Nothing chosen | The external drive with the most free space, if one is connected |

To install somewhere else on the drive, click **Change Location** in Connect and pick a folder on `Y:`.

<img width="370" alt="Change Location" src="https://github.com/user-attachments/assets/44c1cbfe-ff46-4878-a2e4-49245b7059fb" />
<img width="370" alt="Select the drive" src="https://github.com/user-attachments/assets/688a0584-1884-4be9-9144-0a06121a7333" />
<img width="370" alt="Create the Ubisoft folder" src="https://github.com/user-attachments/assets/21ae94ab-6d2c-47e6-8939-cf566c4a7e51" />

See [Where games go](user-guide.md#where-games-go) for more on game folders.

## Play a game

1. Open the **Ubisoft** page. Installed games are listed there.
2. Select a game.
3. Pick a graphics lane from the menu beside **Play** if you want a different one.
4. Click **Play**.

- MetalSharp starts Ubisoft Connect if it is not running.
- Stop a game with **Stop** or <kbd>⌘</kbd><kbd>⌥</kbd><kbd>Q</kbd>.
- Ubisoft games you own on Steam stay on the **Steam** page.

## Change a game's settings

Click the gear on the game to open its settings. They are the same as for every other store. See [Game settings](user-guide.md#game-settings).

## Uninstall Ubisoft Connect

1. Open the **Ubisoft** page.
2. Click the gear beside the launcher button and choose **Uninstall Ubisoft Connect…**.
3. To delete the games too, tick **Also delete the games folder and every game in it**.
4. Click **Uninstall**.

This removes Ubisoft Connect and its Wine prefix.
