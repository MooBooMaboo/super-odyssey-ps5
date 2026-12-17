## Fixed

- **DLSS / DLAA, FSR, frame generation and ambient occlusion turning off indoors** (#264): inside the Odyssey, and in some rooms entered from a kingdom, these settings stopped working because the game draws its glow there differently. They now work there too.
- **Warp points doing nothing on the map** (#252): with a mouse connected, a tiny mouse movement could move the map's travel question to "No", so pressing A with a controller or the keyboard did nothing. Now only a real mouse movement moves the selection. Not yet confirmed by the reporter.
- **Older AMD and Intel drivers** (#260, #263): the game no longer builds, at start, some prepared drawing setups that these drivers don't support. This is one cause we found of trouble on these drivers; it is not yet confirmed to stop the crash on RX 500 cards.
- **No text on Linux with Snapdragon graphics (Turnip)** (#193): the game's text, menus and HUD now show on GPUs that limit how much of the game's memory one shader can read. Thanks @RxVreality.

## New

- **Steam Controller (2026) grip haptics** (#262): with RenHDrum haptics on and the game reading the controller itself (Steam Input off for the game), the new Steam Controller's grips rumble too. Experimental: not tested on the controller yet.
