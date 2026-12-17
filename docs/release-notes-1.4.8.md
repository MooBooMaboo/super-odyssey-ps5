## Fixed

- **Slow story scene on NVIDIA cards** (#308, #310, #317): when the GPU falls far behind for several frames in a row, as in Mario's flashback to Peach and Bowser on some RTX 30 cards, the game now hands it its work in fewer pieces. I couldn't make this scene slow on my PC, so I'm not sure this fixes it. If it still happens, the log now says which part of the picture is slow.
- **Borderless with VSync Off** (#305): stays a window on NVIDIA cards, so Alt+Tab no longer minimizes the game. VSync On works as in 1.4.6. Thanks to @Gurkenwasser156 for this one.
