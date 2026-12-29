# The thermals and the wind

How the air moves in `FLIGHT.EXE`, as found for the `fu1995` weather (`src/weather`).
Addresses are those of the file image of the first DOS build, as in [FORMATS.md](FORMATS.md);
numbers are 16.16 fixed point in the game.

The game has two kinds of weather, both chosen in its options: thermals on or off (option
11), and a wind with a direction (12) and a strength (13). A session starts with the thermals
off and the wind calm (`0x73BA8`). A flight in the glider has the thermals whatever is set
(`0x60FDD`), and the setting comes back after it (`0x64056`).

## Where the thermals are

Each area's file lists ten places for a thermal: records 2 to 11 of resource `0x0807`
([FORMATS.md](FORMATS.md)), each with the radius of a core in metres and a strength in m/s.
A record counts if its tile lies in the area (`0x7F5F7`).

As the world is set up (`0x7F558`, called at `0x60ADC`) three of them are chosen: the first
two that count, and one of the rest by chance (`rand()`, `0x93081`, started from the clock).
So two of an area's thermals are always where they were and the third moves. They stay for
the whole flight.

The ground beyond the area is the area mirrored, and so are its thermals: each goes into the
table at `0x1AFA00` four times, once for each reflection within twice the area's width and
height, after which everything repeats. An entry is x, y, the height of the ground
there, the core and the strength.

## The lift

`0x171A4`, with d the distance from the thermal's middle:

    R    = 5 × core
    lift = strength × density(z) / density(0) × (R − d) / R     m/s, upwards

- It begins 50 m above the ground under the thermal, at once, and has no top. It only gets
  weaker as the air gets thinner.
- It is strongest in the middle and falls evenly to nothing at R. There is no sinking air
  around a thermal.
- Where two overlap, the later one in the table counts, not the sum.
- While looking for thermals the game works the air's density out again, for the height it
  is looking at; the rest of the step then uses that one, where without thermals it is the
  density at the height the step began at. The `fu1995` engine does the same.

## The wind

The options set where the wind blows *to* (`0x73828`), one of eight directions, and how
hard: calm 0, breeze 5, moderate 10, strong 15 or full 20 mph.

`0x17038` gives the wind at a place. From 500 m above the ground it is the same everywhere.
Below that a part of it follows the ground, all of it at the ground and none at 500 m. That
part is

    (n.z × w.x, n.z × w.y, −n.x × w.x − n.y × w.y)

with n the ground's normal (`0x2E76C`, of the triangle of the terrain's 12 m grid) and w the
wind. So the wind goes up the windward side of a hill and down behind it, and there is
ridge lift to soar on. There are no gusts.

An aircraft that starts on the ground settles on its wheels without wind (`0x616F1`).

## What is seen of it

With the thermals on, the game shows each of them, and each reflection, by puffs that shoot up
from the ground in its middle (`0x7FD20` finds the nearest copy, `0x7FAB8` sends them out and
moves them, `0x7FB8C` draws them). They are the particles its smoke is made of, too
(`0x6AD5C` makes an emitter, `0x6B898` sends out, `0x6B008` moves, `0x6C11C` draws):

- An eighth of a second passes for them at every picture (`0x1AFC26`), however long that
  took, and only while something of the thermal is in view.
- 0.7 puffs a second, by chance, at most 20 at a time. Each lives for 20.2 to 22.2 s.
- It starts at 105 m/s upwards, and takes on the air's speed at the ground, by 2 % of the
  difference a second: after 20 s it is about 1,700 m up. The lift plays no part in it.
- It is a disc with a radius of 40 × (0.8 + 200 × age / life) / distance pixels, at most 52, in a
  picture 320 across. That is up to 50 m, which says nothing about the thermal's width.
- It turns what is behind it a sixteenth towards a dull red (128, 80, 80), all its life
  (`0x7F5BD`, `0xC3088`).

The airplane's smoke starts at rest and takes on the speed of the air it came out in, wind
and lift, by 89 % of the difference a second (`0x60BDF`, `0x62ADF`).

## The port

`Fu1995Weather` is written in the game's own arithmetic. `research/oracle/weathertest` compares
it with the game's code on a memory dump: the three thermals chosen for 100 seeds, 150,000
winds in all directions and strengths, and 50,000 lifts are the same to the bit, and so is
every step of all five aircraft flown through thermals and wind, until they come near the ground.

The puffs are `fu::ThermalPlumes`, the smoke `fu::SmokeTrail` (`src/core`). Both put their particles
into one `fu::ParticleSystem`, which moves, sorts and draws them together. `weathertest` follows
1,300 of the game's puffs with ours: they stay within 3 m of each other over the 1,700 m, and
there are as many. How the game draws them was read, not compared.

Different from the game:

- an eighth of a second is one here, at any frame rate, and the puffs also move out of view;
- the smoke itself looks and is spread as before, only its drift is the game's.

## The custom weather

`Fu1995Weather` does what the game does and no more. What the game doesn't have goes into
`CustomWeather` (`custom`), our own. It takes the lift in a thermal and the wind from
`Fu1995Weather`, and differs in where the thermals are:

- Each flight has new ones, one in every square of 5 × 5 tiles (3.8 km), whether or not the area
  lists places. All of them stand, instead of three. That makes 4 to 8 over Samedan, about 28 over Boulder
  and Truckee, 50 over Wanaka. (The game's own areas have three on 40 to 50 tiles, so a little
  more.) The parts of squares left at the east and south edges get one by that chance.
- They favour slopes that face the sun of the photos. For each square 30 random spots are looked
  at, and one is drawn, each with a chance of (n · s)⁴, n being the ground's normal over 100 m and s the
  direction to the sun. With the sun 45° up, a slope of 30° that faces it has 3.5 times the
  chance of level ground, and one that faces away a fiftieth. The shadows of mountains don't count.
- None stands on a lake or within 60 m of one, where the area says where its lakes are
  (`water.png`). The game's areas don't say it.
- The core is 30 to 90 m and the strength 3 to 9 m/s, by chance, as most of the game's have.

Unless you choose, a flight has `fu1995` in the game's areas and `custom` in others ("automatic").
A custom area lists no places for thermals, so with `fu1995` it has none, only the wind.

With "show the wind" the wind is drawn as light blue stream lines (`fu::WindLines`) over the tile
the aircraft is over and the eight around it. They start 40, 150 and 400 m above the ground, 256 m apart
in each layer, and follow the air for 960 m, so they climb over hills and bend up in a thermal.
Pulses run along them as fast as the air. They need a wind: thermals alone show none.

Puffs are drawn up to 10 km away, fainter from 8 km. The game's areas are too small for that to
show.

## Another weather

`fuweather::Weather` (`src/weather/include/fuweather/Weather.h`) is a black box, as a flight
engine is: `reset()` gives it an area and the player's conditions, and `air()` says how fast the
air moves at a point. Register one with `WeatherRegistry` and it is in the options, the
panel and `--weather`. The flight engines ask it at every step, all three of them, and it can be
changed in flight. There are three: `fu1995`, `custom`, and `none`, still air.
