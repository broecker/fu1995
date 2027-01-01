# fu_area: custom areas from open data

Makes the areas `flight_unlimited` can fly over beside the game's own (see "Custom areas" in
the main README). Not needed to build or fly anything. Python 3.11 or later:

```sh
pip install -r requirements.txt
python fu_area.py build samedan                # to ~/.local/share/fu1995/areas
python fu_area.py check ~/.local/share/fu1995/areas/samedan.zip
```

`build` downloads the photos and heights that cover the area, at the detail needed, and
keeps them in `~/.cache/fu1995`. It then

1. puts them on a flat grid of the game's tiles, true to scale and with north up;
2. marks the lakes, and sets the ground under each to its water level;
3. levels the runways: all ground under them, and between the first one and the taxiway's
   start position, gets the average height of the first runway's two ends, and blends into
   the ground beside it over 150 m (`blend`);
4. writes the zip file, reads it back, and only then puts it in place.

## Recipes

| Recipe | Tiles | Photo | Heights |
|---|---|---|---|
| `samedan` | 12 x 12 | SWISSIMAGE, 1.5 m a pixel | swissALTI3D |
| `boulder` | 39 x 18 | NAIP, 3 m a pixel | 3DEP, 10 m |
| `truckee` | 28 x 35 | NAIP, 3 m a pixel | 3DEP, 10 m |
| `wanaka` | 46 x 27 | LINZ, 3 m a pixel | laser scans of LINZ around the airfield, contours elsewhere |

A recipe is a short TOML file; [`recipes/samedan.toml`](recipes/samedan.toml) shows what
goes into it. Its file name becomes the area's name for `--area`. Places are latitude and
longitude in degrees, headings degrees clockwise from north. The two start positions should
be near opposite ends of the runway: a flight that starts in the air heads from the
taxiway's to the runway's.

For a place without a built-in source, give your own GeoTIFFs, in any projection, and a
`credit` in the recipe:

```sh
python fu_area.py build my-field.toml --photo a.tif b.tif --heights c.tif
```

`map_picture = "my-field.png"`, a file beside the recipe of up to 64 x 64 pixels with a
transparent background, stands on the game's map where the airfield is; without it there is a
pin. `map_offset = [2, 10]` moves it, in the map's pixels. Leave out a shadow: the simulator
draws one, and takes it away while the picture is pressed.

`loading_picture = "my-field-greetings.jpg"`, a JPEG or PNG beside the recipe, shows while the area
loads, like the game's "Greetings from ..." pictures. See
[docs/CUSTOM_FBO.md](../../../docs/CUSTOM_FBO.md#the-loading-screen).

`fbo = "my-fbo.glb"`, a file beside the recipe, is the room of the main menu; without it, it is
Sedona's. `fbo = [lat, lon, heading]` under `[start]` says where it stands and what its windows
look at, `fbo_height = 4` how far over the ground. See
[docs/CUSTOM_FBO.md](../../../docs/CUSTOM_FBO.md).

`towplane = "my-field-tow.rec"`, a flight recorded in `flight_unlimited` beside the recipe, is
what tows the glider off the runway. To put one into an area that is already made, or another in
its place:

```sh
python fu_area.py towplane ~/.local/share/fu1995/areas/samedan.zip flight.rec
```

How to record one: [The glider's tow](../../../README.md#the-gliders-tow).
Samedan, Boulder and Truckee have theirs in `recipes/`.

`sun = [155, 45]` puts the sun where it was when the photo was taken: degrees clockwise from
north, and degrees up. Without it the sun is where the game always has it, in the
north-west, and the shadows in a photo from north of the tropics point towards it.

`remove_sunlight = true` then takes that sun's light out of the photo: slopes get the
brightness they would have on flat ground, and the shadows of mountains are brightened. The
simulator lights the ground itself, from the same sun, also where the area is mirrored
beyond its edges. Shadows of trees and houses stay, and faint edges of the mountains'.

Where a survey took several days, `[[other_suns]]` gives a part of the area, an `outline` of
places, a `sun` of its own ([`recipes/wanaka.toml`](recipes/wanaka.toml) has three). Where
two outlines overlap, the first counts. The simulator's sun stays `sun`.

`heights` may be a list, the best source first: the next one fills its holes, and is moved
to its height along the edges, over 400 m.

`photo = "linz:otago/otago_2017-2019_0.3m"` names one of the
[surveys of New Zealand](https://github.com/linz/imagery), by its folder in the bucket.

`credit = "..."` adds a line for your own sources, `lakes = false` leaves the lakes out, and
`photo_year = 2019` takes photos no newer than that. `even_lakes = true` gives lakes of a
square kilometre and more one colour, the photo's own middle one, from 300 m off the shore
on: photos of large lakes are a patchwork of blues and glare (Truckee uses it for Lake
Tahoe).

## Sources

| | For | Terms |
|---|---|---|
| swisstopo | photos and heights of Switzerland | [any use](https://www.swisstopo.admin.ch/ogd-conditions), naming the source |
| NAIP, from Microsoft's Planetary Computer | photos of the United States, mostly the lower 48 | public domain |
| USGS 3DEP | heights of the United States, 1/3 arc-second | no restrictions |
| LINZ | photos (`linz:` and a survey) and heights of New Zealand: `linz-lidar`, 1 m but not everywhere, and `linz-contours`, 8 m | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), naming the owners |
| Copernicus GLO-30 | lakes; heights elsewhere (`heights = "copernicus"`, 30 m) | free, with a fixed notice |

The tool writes what each source asks for into the area's `credit`. The simulator's font ends at
U+00FF, so letters after it, such as ā, are written without what is above them. No photos or heights
belong in this repository.
