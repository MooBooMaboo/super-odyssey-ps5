## Fixed

- **Dynamic resolution above 60 FPS**: it only lowered the picture to hold 60. It now aims for the frame rate you chose.

## New

- **Shadow quality: Low** (Graphics): half-size shadow maps, for integrated and older graphics cards. Shadow edges are rougher.
- **Vulkan 1.2 cards** (experimental): the game should now start on older graphics cards whose driver has no Vulkan 1.3, if it has the extended dynamic state extensions. I don't have such a card, so this is only tested in a forced Vulkan 1.2 mode.
- **Low-End preset**: it also turns smooth gradients off, which saves graphics memory. So does the first start on integrated graphics.
