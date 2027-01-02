# Downloadable maps

**Not tried on a console yet.** These steps should work from how the game and the SDK look for maps. If you try them, please open an
issue and say how it went.

The second disc of Halo 3: ODST (Halo 3: Mythic) has the 13 maps that were downloads: Rat's Nest, Standoff, Foundry, Ghost Town,
Blackout, Avalanche, Cold Storage, Assembly, Sandbox, Orbital, Longshore, Citadel and Heretic.

1. On a computer with Python 3.8 or later, get [the code](https://github.com/nx-mod/halo3-nx) and run this in its folder with your own
   disc, as an `.iso` or an extracted folder:

   ```
   python3 tools/extract_dlc.py "Halo 3 ODST Disc 2.iso"
   ```

   It makes a folder named `mythic`.
2. With the game closed, copy the `mythic` folder to the SD card, here:

   ```
   switch/halo3-nx/halo3/0000000000000000/4D5307E6/00000002/mythic
   ```

   Make the folders that are missing. Leave everything else in `halo3/` alone: your saves are there.
3. Start the game and look for Foundry among the maps of a custom game.

To undo it, delete the `mythic` folder.

Do not put these files in `game/maps`: the game looks for downloaded maps in a folder of their own.
