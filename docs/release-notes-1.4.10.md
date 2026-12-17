## Fixed

- **2–5 FPS slowdown in the Bowser flashback on NVIDIA cards** (#317, #308, #310): fixed the root cause in the shader translator — small branchy shaders (like the flashback's heat haze) now emit flat ordered blocks instead of a `switch (pc)` loop, restoring full 60 FPS with heat haze intact. Confirmed on an affected RTX 4050 Laptop. Thanks to `@stepsy`, `@LeEpic69`, `@Lcastellanos5686`, and everyone who sent logs and ran tests!
- **First-launch note:** Because the shader translator changed, your shader cache will update once on startup.
