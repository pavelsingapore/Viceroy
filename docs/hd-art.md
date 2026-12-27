# High-Resolution Art and the Layered Map

Viceroy can show high-resolution PNG art in place of the original 1994 images. Every file is optional: an image without a replacement uses the original art, so old and new images can be mixed. The feature changes drawing only. Rules, map data and saved games are untouched.

Never commit original game art, or art redrawn from it, to this repository.

The folder `BDARK` holds the seats of government, which the city view takes from the second building set of 1994: the low hall (`009`), the large town hall (`010`) and, while the trial option `colonial_government` is on, `011` and `030`.

## Turning it on

The option is **High-Resolution Art & Map** (`hd_art`, on by default) under **Viceroy Options -> Advanced -> Display & Scaling**. When it is off, the game draws the original map, art and pixel fonts.

The game uses the first `hd` folder that exists:

1. `--hd-art=<dir>`
2. `<folder of the program>/hd`
3. `<folder of the program>/../hd`
4. `<folder of the program>/../share/Viceroy/hd`
5. `./hd`

Without any `hd` folder, the layered map is still used, painted from the original terrain sprites.

## Text

With the option on, text is drawn from the outline font `fonts/AlegreyaSans-Bold.ttf` (SIL Open Font License, see `fonts/AlegreyaSans-OFL.txt`) instead of the enlarged pixel fonts. The game looks for the `fonts` folder beside the program, one folder up, in `../share/Viceroy/fonts`, and in the current folder. Without the file, the pixel fonts are used. Colony names, numbers and order letters on the map, and the tutorial windows, use `fonts/Caudex-Bold.ttf` instead (same license, `fonts/Caudex-OFL.txt`); `FontType::Book` and `FontType::BookTiny` select it. Where a font has a second set of digits as tall as the capitals (OpenType feature `lnum`), the game uses those.

The original `.FF` fonts still decide the line height, the colors and the greatest width. The smooth letters are 12% smaller, stay on the middle of their line, and a string is never wider than in its pixel font, so it fits wherever the original did. Code that places text must measure it with `SmoothText::measure()` or with a helper built on it (`Screen::measureText`, `DialogRenderer::calculateTextWidth`). A long text can therefore wrap in fewer lines than with the pixel fonts.

## Files

| Path | Replaces |
| :--- | :--- |
| `hd/pictures/NAME.png` | `NAME.PIK`. Same proportions as the original. |
| `hd/pictures/OPENMENU_TITLE.png` | The title of the main menu as a transparent picture in the frame of `OPENMENU.png`, drawn over it. Left out when missing, for a menu picture that contains the title. |
| `hd/pictures/COLONY_PIER.png` | The end of the pier in the frame of `COLONY.png`, transparent around it. It is drawn in front of the first ship in port. Left out when missing. |
| `hd/pictures/WOOD.png` | One seamless board in the proportions of the screen (320x200 original pixels), repeated and never stretched. Used for everything the game tiles with `WOODTILE.SS` (dialogs, menus, bars, side panel) and for the plain backgrounds `WOODPANL.PIK` and `WOODPAN2.PIK`. |
| `hd/sprites/SHEET/NNN.png` | Sprite `NNN` (three digits, from `000`) of `SHEET.SS`. |
| `hd/sprites/ICONS/NNN_sea.png` | The same ship in the water (at sea on the map, in the European harbor and in a colony's port), with a waterline and wake. Falls back to `NNN.png`. |
| `hd/sprites/ICONS/010_tribe.png` (also `011` to `013`) | Pennants of a village in shades of grey, in the frame of the village. The game colors them for the tribe. Without the file, camps and longhouses get the colored pixels of the original. |
| `hd/map/NAME_1.png` ... `NAME_3.png` | Repeating ground texture. Names: `tundra`, `desert`, `plains`, `prairie`, `grassland`, `savannah`, `marsh`, `swamp`, `scrub`, `arctic`, `ocean`, `sealane`, `unexplored`, and `beach` for the sand along the coast. |
| `hd/map/road_1.png` | Repeating earth for the roads, 1024 px for 4x4 tiles. A road is about 23 px wide at that size. Without it, roads have one plain color. |
| `hd/map/field_1.png` | Repeating furrows for plowed fields, 1024 px for 4x4 tiles, transparent where the ground shows through. The game makes the soft edge, and neighboring fields join. Without it, the sprite `PHYS0` 149 is used. |
| `hd/map/forest_1..3.png`, `hill_1..3.png`, `mountain_1..3.png` | Transparent clumps placed on top of the ground. |
| `hd/map/leafy_1..3.png`, `hd/map/pine_1..3.png` | Single transparent trees, drawn to the scale of a clump of 896 pixels. With these files, forests are planted tree by tree without a visible pattern, and the `forest` clumps are not used. Up to 8 of each. |
| `hd/map/tree_<ground>_1..8.png` | Trees for the forests on one ground (`tree_swamp_1.png`), drawn to the same scale, with the foot at the bottom edge. A ground without them gets the `leafy` and `pine` mix. |
| `hd/map/cactus_1..6.png` | A transparent cactus or desert bush, drawn for a tile of 256 pixels. With these files, scrub is drawn as plain `desert` with cactus standing on it. |
| `hd/map/rock_1..3.png`, `boulder_1..3.png`, `tuft_1..3.png` | Small transparent pieces scattered along the coast. Left out when missing. |

- A sprite must fill exactly the frame of the original sprite, transparent parts included. About 16 times the original size is enough.
- Ground textures are square, repeat at their edges, and cover 4x4 map tiles (1024 px is a good size). Variants should differ only a little.
- A clump is framed as one map tile. The game shrinks, moves and clips clumps beside water, so the art needs no margin.
- The layered map does not use these `PHYS0` sprites: 000-031, 080-088, 104-147, 150-153.

`export_art <game data dir> <out dir>` (in `tools/`) writes the original images under these names, as a starting point.

## How it works

- `ImageUtils` (`sdlutil`) reads PNG files with `stb_image.h` (public domain) and resizes them.
- `HdArt` attaches larger textures to an original-size base texture. Layout code keeps reading the original size, and `HdArt::renderCopy`, used instead of `SDL_RenderCopy`, picks the best size. Source rectangles stay in original pixels. New drawing code should use `HdArt::renderCopy`.
- Resource icons are shown at 90% of their art, around the middle of the tile. Those on land get a thin black outline when they are loaded, so the art should not have one.
- Units and wagons that have replacement art get a soft ground shadow made from their own outline (`HdArt::makeGroundShadow`). Original sprites keep the original drop shadow, and ships at sea have none. Resource icons have an outline and no shadow.
- `LayeredMap` paints the map in chunks of 8x8 tiles on worker threads, at 16 to 128 pixels per tile. Land is transparent over two water layers. Tile shapes serve only as soft masks between terrain types; coasts get a beach of varying width, surf and shallow water, and reach out below colonies and native villages, whose pictures are wider than a tile (`settlementGround`); rivers widen where they meet the sea; rivers sweep from tile to tile in smooth bends (`riverPaths`) and pass behind trees and cactus; fields and roads lie on the ground below everything that stands on it, roads are smooth curves in eight directions that both tiles at an edge agree on (`roadPaths`), trees and cactus keep off them, and they are painted once more over hills and mountains; single trees, hills, mountains and cactus are drawn from north to south, and resources go on top. Trees are scattered by a fixed pattern (`treePattern`), keep off the sea and off rivers, and become smaller where room is short. A chunk is painted again only when its tiles change, and chunks not in use are dropped above a memory limit.
- Units, villages, colonies and labels are drawn over the map each frame.

`layered_map_tests` checks that each tile shows its own terrain, that hidden tiles stay hidden, that chunks join without a seam, and that replaced images keep their original size.

The opening, the victory celebration and the signature consist of hundreds of small frames (`OPEN*`, `CLOS-*`, `DEC-*`, `MPS*`); the king and the banners of the throne room (`KING1`, `KINGLOSE`, `KINGWIN`, `ENGLND1` to `DUTCH2`) follow the same rules. Frames without a file are enlarged smoothly by `HdArt::smoothOriginal`, and so are pictures (`*.PIK`) without a file. All other sprites without a file stay as they are. Frames of these sheets drawn at exactly 16 or 8 times the original may be larger than the 1994 frame by the same margin on all sides, so that nothing is cut off at the old edges; positions and the step from letter to letter stay those of the original frame.
