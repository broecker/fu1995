"""Takes the sun out of an aerial photo: where the heights and the sun's place say
that a slope got more or less light, or lay in a mountain's shadow, the photo is
divided by that light. Trees and houses keep their shadows, since the heights are
those of the bare ground."""

import math

import numpy as np
from PIL import Image
from scipy import ndimage

NEAR = 40.0  # metres: how far a shadow's edge may be from where it is expected
# The least of the sky's light on flat ground, to the sun's straight on it: red,
# green, blue. Less would brighten the dark forests that grow on shady slopes.
LEAST_SKY = (0.15, 0.25, 0.25)
MOST_GAIN = 9.0


def to_linear(photo):
    x = np.arange(256) / 255
    return np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4).astype(np.float32)[photo]


def from_linear(x):
    x = np.clip(x, 0, 1)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * x ** (1 / 2.4) - 0.055)


def resized(array, shape, box=None, how=Image.BILINEAR):
    return np.asarray(Image.fromarray(array).resize((shape[1], shape[0]), how, box=box))


def towards(sun):
    """The unit vector to the sun: east, north, up."""
    azimuth, elevation = np.radians(sun)
    return (
        math.sin(azimuth) * math.cos(elevation),
        math.cos(azimuth) * math.cos(elevation),
        math.sin(elevation),
    )


def slopes(heights, size, sun):
    """The cosine between each piece of ground and the sun, below 0 where it faces
    away, and how much of the sky the ground sees."""
    south, east = np.gradient(ndimage.gaussian_filter(heights, 5 / size), size)
    up = 1 / np.sqrt(1 + east**2 + south**2)
    e, n, u = towards(sun)
    return (-east * e + south * n + u) * up, (1 + up) / 2


def in_sun(heights, size, sun):
    """1 where the sun reaches the ground, 0 in the shadow of other ground."""
    e, n, u = towards(sun)
    flat = math.hypot(e, n)
    lit = np.ones_like(heights)
    if flat < 1e-3:
        return lit
    climb = u / flat * size  # of the sunbeam, per pixel
    rows, columns = heights.shape
    highest = heights.max() - heights.min()
    k = 1
    while k * climb < highest and k < max(rows, columns):
        x, y = round(e / flat * k), round(-n / flat * k)
        if abs(y) >= rows or abs(x) >= columns:
            break
        here = np.s_[max(0, -y) : rows - max(0, y), max(0, -x) : columns - max(0, x)]
        there = np.s_[max(0, y) : rows - max(0, -y), max(0, x) : columns - max(0, -x)]
        above = heights[there] - heights[here] - climb * math.hypot(x, y)
        lit[here] = np.minimum(lit[here], np.clip(0.5 - above / 4, 0, 1))
        k += max(1, k // 25)
    return lit


def snapped(lit, light, size):
    """Moves the shadows' edges to where the photo has them. Around each edge the
    ground in the sun and in the shadow has two brightnesses; a pixel belongs to
    the nearer one."""
    bright = np.log(ndimage.uniform_filter(light, 3) + 0.002)

    def sides(metres):
        """How dark each pixel is between the sunny and the shaded ground around
        it, 0 to 1 and beyond, and how much of that ground is shaded; NaN where
        there aren't both."""
        reach = 2 * round(metres / size) + 1
        middles, parts = [], []
        for member in (lit > 0.95, lit < 0.05):
            member = member.astype(np.float32)
            parts.append(ndimage.uniform_filter(member, reach))
            middles.append(ndimage.uniform_filter(bright * member, reach) / np.maximum(parts[-1], 1e-3))
        apart = middles[0] - middles[1]
        both = (parts[0] > 0.02) & (parts[1] > 0.02) & (apart > 0.5)
        return np.where(both, (middles[0] - bright) / np.maximum(apart, 0.5), np.nan), parts[1]

    dark, _ = sides(2.5 * NEAR)
    around = 2 * round(NEAR / size) + 1
    edge = ndimage.maximum_filter(lit, around) - ndimage.minimum_filter(lit, around)
    weight = np.where(np.isnan(dark), 0, np.clip(1.5 * ndimage.uniform_filter(edge, around), 0, 1))
    guess = np.nan_to_num(np.clip(2.4 - 3 * dark, 0, 1))
    out = lit + (guess - lit) * weight
    # A hole in a shadow that is as dark as the shadow isn't one.
    dark, part = sides(8 * NEAR)
    hole = np.nan_to_num(np.clip(6 * dark - 4.2, 0, 1)) * (part > 0.25)
    return np.minimum(out, 1 - ndimage.uniform_filter(hole, 3))


def skylight(light, direct, sky, lit, usable, least):
    """The sky's light as a part of the sun's, on slopes in the sun: what makes the
    ground's own brightness the same whichever way it faces."""
    ground = usable & (lit > 0.95) & (sky < 0.995)
    a, d, s = (np.log(light[ground] + 0.003), direct[ground], sky[ground])
    if len(a) < 1000:
        return 2 * least
    step = max(1, len(a) // 200000)
    a, d, s = a[::step], d[::step], s[::step]
    tries = np.geomspace(least, 3, 60)
    return float(min(tries, key=lambda m: abs(np.corrcoef(a - np.log(d + m * s), d)[0, 1])))


def shadow_skylight(light, direct, sky, lit, usable, size, open_sky):
    """The same in the mountains' shadows, from the ground on both sides of their
    edges. It is less there, as mountains hide much of the sky."""
    near = round(90 / size)
    dark, bright = lit < 0.05, lit > 0.95
    dark &= ndimage.uniform_filter(bright.astype(np.float32), 2 * near + 1) > 0.05
    bright &= ndimage.uniform_filter((lit < 0.05).astype(np.float32), 2 * near + 1) > 0.05
    dark &= usable
    bright &= usable
    if min(dark.sum(), bright.sum()) < 500:
        return open_sky
    own = np.median(np.log((light[bright] + 0.001) / (direct[bright] + open_sky * sky[bright])))
    return float(np.exp(np.median(np.log((light[dark] + 0.001) / sky[dark])) - own))


def remove(photo, heights, sun, metres, leave=None):
    """Changes the photo, `metres` wide. `heights` stand on pixels of any size
    that cover the same ground. So does `leave`: True where the photo stays as it is,
    on lakes and where the sun was elsewhere. Returns how much of the other ground
    lay in shadows."""
    shape = heights.shape
    size = metres / shape[1]
    small = np.stack([resized(to_linear(photo[..., c]), shape, how=Image.BOX) for c in range(3)], -1)
    usable = np.ones(shape, bool)
    if leave is not None:
        usable = resized(ndimage.binary_dilation(leave).astype(np.uint8) * 255, shape) < 1
    facing, sky = slopes(heights, size, sun)
    lit = in_sun(heights, size, sun)
    lit = snapped(lit, small.mean(-1), size)
    direct = np.clip(facing, 0, 1)
    flat = math.sin(math.radians(sun[1]))
    weight = ndimage.gaussian_filter(usable.astype(np.float32), 6 / size) * usable
    sunny, shaded = [], []
    for c in range(3):
        open_sky = skylight(small[..., c], direct, sky, lit, usable, LEAST_SKY[c])
        shade = shadow_skylight(small[..., c], direct, sky, lit, usable, size, open_sky)
        sunny.append((direct + open_sky * sky) / (flat + open_sky))
        shaded.append(shade * sky / (flat + open_sky))

    # Ground that would come out much brighter than the sunny ground around it
    # was in the sun: treetops, and ridges that the heights don't have.
    green = small[..., 1]
    member = ((lit > 0.95) & usable).astype(np.float32)
    evened = green / sunny[1]
    usual = float(np.median(evened[member > 0])) if member.any() else 1.0
    reach = 2 * round(3 * NEAR / size) + 1
    rest = 0.02  # where little is sunny, the whole photo's usual brightness counts
    most = ndimage.uniform_filter(evened * member, reach) + rest * usual
    most *= 1.3 / (ndimage.uniform_filter(member, reach) + rest)
    needed = (green / most - shaded[1]) / np.maximum(sunny[1] - shaded[1], 1e-3)
    lit = np.maximum(lit, np.clip(needed, 0, 1))
    gains = [1 / (lit * a + (1 - lit) * b) for a, b in zip(sunny, shaded)]
    # All three colours are held back together, or the shadows would turn blue.
    held = np.minimum(1, MOST_GAIN / gains[1])
    # And one that is held back since it would be too bright wasn't in the blue
    # light of a shadow either.
    dimmed = np.clip(np.maximum(1, most / np.maximum(green, 1e-4)) / (gains[1] * held), 0, 1)
    for c, gain in enumerate(gains):
        gain = gains[1] * (gain / gains[1]) ** (dimmed**2) * held * dimmed
        gain = (1 + (gain - 1) * weight).astype(np.float32)
        # In strips: the whole photo in floating point would take gigabytes.
        per = photo.shape[0] / shape[0]
        for top in range(0, photo.shape[0], 512):
            bottom = min(top + 512, photo.shape[0])
            part = resized(gain, (bottom - top, photo.shape[1]), (0, top / per, shape[1], bottom / per))
            bright = from_linear(to_linear(photo[top:bottom, :, c]) * part)
            photo[top:bottom, :, c] = np.round(bright * 255).astype(np.uint8)
    return 1 - float(lit[usable].mean()) if usable.any() else 0.0
