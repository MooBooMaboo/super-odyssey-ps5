## Fixed

- **Intel HD / UHD graphics crash at the start of play** (#163, #199, #214, #220, #234): 1.2.2 still crashed there. The game's lighting picture is now drawn in a format Intel's driver handles. We have no Intel graphics to test on: please tell us if it still crashes, and attach the new report.
- **Game code that didn't build because an antivirus blocked the compiler** (#244): it is tried again, and if it still fails, setup says to add the game's folder to your antivirus' exclusions.
