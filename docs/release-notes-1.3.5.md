## Fixed

- **Lost graphics card / crash on AMD with Multithreaded rendering on** (#260, #268, #282): on AMD graphics this setting is now ignored and its menu row is greyed out. On our test laptop (Radeon 780M) it crashed every run with it on; now it plays normally.
- **Discord activity not showing**: with a longer Discord profile (avatar decoration, nameplate, server tag) the game failed to connect to Discord without a word. It now reads Discord's whole answer.
- **DLSS / DLAA, frame generation and ambient occlusion off in the Lake Kingdom** (#264): they now work there too.
- **Stutters on integrated graphics**: a freeze of about 150 ms in the Luncheon Kingdom and a smaller one in the Metro Kingdom, on our Radeon 780M.
- **Black boxes and colour blocks in the frog capture flash** (#273): new screen pictures now start cleared. We could not reproduce it here, so this is not yet confirmed.
- **Mouse camera spinning in the Bound Bowl race** (#283): the mouse can no longer turn the camera many steps at once outside Mario's normal camera. Not yet tested in the race.
- **F9 debug dumps** now work (they failed when their folder didn't exist).
- **Crash reasons** are now repeated as the log's last line, so launchers that show only the end of the log show them (#270, #281).
- The menu's hint line no longer lists the Home button when that switch is off (#272).

## New

- **Low-end preset**: on integrated graphics the first start (and the Low-End button) now picks Docked mode at 50% with dynamic resolution, instead of Handheld at 75%. On our Radeon 780M it looks sharper and holds 60 FPS in every kingdom at 1080p.
- **Online: Custom server** row (#266), for a server that isn't in the list (host:port).
- **Controls page**: a warning when an extra action uses a button the game also uses (#276).
