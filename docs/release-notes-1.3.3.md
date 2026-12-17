## Fixed

- **AMD RX 400 / 500 and Vega graphics, broken world since 1.3.0 and a crash after Play in 1.3.2** (#260, #257): the newer Vulkan features that AMD's older driver for these cards (Vulkan below 1.4) draws wrong are now left off on it, as on 1.2.5. Shaders are prepared again once on those PCs. Not yet confirmed on these cards.
- **Intel graphics, crash at the start with game 1.0.0** (#163, #199, #220, #234): on Intel drivers older than 31.0.101.2145, the game now starts its drawing passes in a different way, avoiding the part of the driver that crashed. Shaders are prepared again once on those PCs. Not yet confirmed on Intel hardware; updating to Intel's newest driver for your graphics may also help.
- **Crash after a long session** (#259): with many painted surfaces changing at once (such as Cappy clearing poison), the game could crash after playing for a long time.

## New

- **Online multiplayer downloads SMOO-Plus for you** (Mods & Online, #229): turning on "Online multiplayer (SMOO-Plus)" now downloads SMOO-Plus from its authors' release and checks it, with no mod to install by hand. Off by default; a SMOO-Plus release in the mods folder still works. Thanks @mitch030504.
