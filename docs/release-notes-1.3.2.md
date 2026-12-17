## Fixed

- **Intel graphics, black or broken world since 1.3.0** (#183, #243, #257): a newer Vulkan feature that older Intel drivers (Vulkan below 1.3.250, such as the UHD 620's) offer but draw wrong is now left off on them. Shaders are prepared again once on those PCs. Not yet confirmed on Intel hardware.
- **Intel graphics, crash at the start with game 1.0.0** (#163, #220): the opening's first pictures are now drawn in a format these drivers handle, as 1.2.3 already did for 1.4.1. Not yet confirmed on Intel hardware.
- **HUD position Edges**: the Power Moon row now goes to the edge with the coins in wide windows (21:9, 16:10) instead of staying in the middle.
- **Setup under RecompLauncher** (#255): setup now exits after "Ready to play" instead of waiting forever. Thanks @sevenvista7 for the diagnosis.
- **HDR** (#253): the start screen and the configuration page show correct colours with HDR on.
- **Steam Deck Steam button** (#251): it no longer opens the game's menu under Steam's own. The new switch "Home / Guide button opens menu" is off by default on the Deck; Start + Select still opens the menu.
- **Upscalers**: DLSS, FSR and XeSS modes (Quality, Balanced, Performance) now lower the internal resolution as they should when Internal resolution is Match display or 100%.
- **Fewer hitches**: pipeline cache saving, disk reads, background shader compiles and exclusive fullscreen no longer interrupt play.

## New

- **Clean Snapshot Mode** (Display): hides Snapshot Mode's white frame and button guide, for screenshots without any HUD.
- **Español (Latinoamérica)** in the port's language list (#248), so it no longer switches the game to Spain Spanish.
- **DualSense HD rumble switch** in Controls, with the RenHDrum DLL's status (Windows).
- **Compressed game files** are accepted by setup on Windows and Linux (#182).
- **Action Guide**: the game's own guide opens in your web browser (#157). It is set up from your game file, so if you set up from one before 1.3.2, run setup again to get it.
