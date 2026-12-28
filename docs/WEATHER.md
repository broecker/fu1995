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

## The port

`Fu1995Weather` is written in the game's own arithmetic. `research/oracle/weathertest` compares
it with the game's code on a memory dump: the three thermals chosen for 100 seeds, 150,000
winds in all directions and strengths, and 50,000 lifts are the same to the bit, and so is
every step of all five aircraft flown through thermals and wind, until they come near the ground.

Not ported:

- the particles the game draws rising in the thermals (`0x7FD20`, `0x7FAB8`, `0x7FB8C`);
- smoke that drifts with the wind and the thermals (`0x6B898`).

Our own: areas that aren't the game's list no places for thermals yet, so they have wind
only.

## Another weather

`fuweather::Weather` (`src/weather/include/fuweather/Weather.h`) is a black box, as a flight
engine is: `reset()` gives it an area and the player's conditions, and `air()` says how fast the
air moves at a point. Register one with `WeatherRegistry` and it is in the options, the
panel and `--weather`. The flight engines ask it at every step, all three of them, and it can be
changed in flight. There are two: `fu1995`, and `none`, still air.
