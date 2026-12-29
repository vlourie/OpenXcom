# Kill Log

This optional mod requires an OXCE-HD build with Kill Log support. Copy the
`KillLog` folder into your active user folder under `mods` and enable
**Kill Log** in **Mods**. Disable it there to hide the feed.

The Battlescape shows up to five recent events, including casualties outside
the current view. A colored item marks a kill. A gold **Zz** marks a knockout.
Deaths from bleeding, fire or other hazards show the cause and the victim.

In `KillLog.rul`, `custom` sets the number of seconds per entry (1 to 120).
The decimal RGB values in `color`, `color2` and `border` control player,
hostile and neutral names respectively. The classic renderer uses the nearest
available colors in the tactical palette.
