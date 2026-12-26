"""Redraw Chroma's custom lighting with the lights that the unmodded game has.

Chroma gives every lamp its own colour. The game itself has six light colours per difficulty
(left, right and white, plus a boosted set), free brightness, flashes, fades and transitions.
This module works out what each lane of lamps shows as a whole, chooses the six colours that
fit this difficulty best and writes ordinary light events.

It is an approximation: lamps of one lane can no longer differ. The result is only used when a
simulation shows that it is clearly closer to the original than removing the mod data.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

LANES = frozenset({0, 1, 2, 3, 4, 6, 7, 10, 11, 16, 17, 18, 19})
OFF, ON, FLASH, FADE, TRANSITION = range(5)
RIGHT, LEFT, WHITE = range(3)  # Order of the game's event values: 1-4, 5-8 and 9-12.
PALETTE = ("_envColorRight", "_envColorLeft", "_envColorWhite")
# The game's own red and blue, used only for the few events that have no custom colour.
FALLBACK = np.array([[0.188, 0.675, 1.0], [0.85, 0.085, 0.085], [1.0, 1.0, 1.0]])
FADE_BEATS, LONGEST_BEATS = 1.0, 64
GAP = 0.002  # Beats between two changes that would otherwise coincide.
STEP = 0.04  # Smaller brightness steps than this are not visible.
MAX_BRIGHTNESS = 2.0
MIN_EVENTS, REQUIRED_GAIN = 20, 0.7


@dataclass
class Light:
    """What one whole lane shows from this beat on."""

    beat: float
    lane: int
    kind: int
    target: np.ndarray
    stripped: tuple  # Kind and colour that the unmodded game shows when the mod data is simply removed.
    after: Light | None = None  # The next change of this lane.

    def at(self, beat):
        """Colour at a later beat, halfway into a transition if one follows."""
        if self.after is None or self.after.kind != TRANSITION:
            return self.target
        share = min(1.0, max(0.0, (beat - self.beat) / max(1e-9, self.after.beat - self.beat)))
        return self.target * (1 - share) + self.after.target * share

    def samples(self):
        """(beat, colour, how long it shows) for every whole beat that this light covers."""
        end = self.after.beat if self.after else self.beat + 1
        end = min(end, self.beat + (FADE_BEATS if self.kind in (FLASH, FADE) else LONGEST_BEATS))
        beat = self.beat
        while beat < end:
            following = min(end, math.floor(beat) + 1)
            yield beat, self.at((beat + following) / 2), following - beat
            beat = following


@dataclass
class Show:
    """The lighting of one chart, before and after it is redrawn."""

    lights: list = field(default_factory=list)
    painted: int = 0  # Light events that carry Chroma data.
    plain: int = 0  # Lit events that use the normal colours.
    events: list = field(default_factory=list)  # (beat, lane, value, brightness)
    boosts: list = field(default_factory=list)  # (beat, boosted)


@dataclass
class Redrawn:
    palette: dict
    shows: list
    before: float  # Remaining difference from the original when the mod data is only removed,
    after: float  # and when it is redrawn.


def _finite(value, default=0.0):
    return float(value) if type(value) in (int, float) and math.isfinite(value) else default


def _rgb(value):
    """Colour times alpha, or None if this is not a usable Chroma colour."""
    if not isinstance(value, list) or len(value) not in (3, 4) or any(type(v) not in (int, float) for v in value):
        return None
    if not all(math.isfinite(v) for v in value):
        return None
    alpha = max(0.0, value[3]) if len(value) == 4 else 1.0
    return np.clip(np.array(value[:3], float), 0, None) * alpha


def _ids(custom):
    for key in ("lightID", "_lightID"):
        value = custom.get(key)
        if type(value) is int:
            return (value,)
        if isinstance(value, list) and value and all(type(v) is int for v in value):
            return tuple(value)
    group = custom.get("_propID")
    if type(group) is int:
        return (("group", group),)
    if isinstance(group, list) and group and all(type(v) is int for v in group):
        return tuple(("group", v) for v in group)
    return None


def _events(data):
    """Both chart formats as (beat, lane, value, brightness, mod data) in playing order."""
    if "_events" in data:
        rows = [(e.get("_time"), e.get("_type"), e.get("_value"), e.get("_floatValue", 1), e.get("_customData"))
                for e in data["_events"] if isinstance(e, dict)]
    else:
        rows = [(e.get("b", 0), e.get("et", 0), e.get("i", 0), e.get("f", 0), e.get("customData"))
                for e in data.get("basicBeatmapEvents") or [] if isinstance(e, dict)]
    rows = [(float(b), t, i, _finite(f, 1.0), c if isinstance(c, dict) else {}) for b, t, i, f, c in rows
            if t in LANES and type(i) is int and 0 <= i <= 12 and type(b) in (int, float) and math.isfinite(b)]
    return sorted(rows, key=lambda row: row[0])


def read(data, colours):
    """Follow every lamp through the song and reduce each lane to the light it gives in total."""
    show, lanes = Show(), {}
    for row in _events(data):
        lanes.setdefault(row[1], []).append(row)
    for lane, rows in sorted(lanes.items()):
        known = {i for row in rows for i in _ids(row[4]) or ()} or {0}
        lamps, stripped, position = {i: np.zeros(3) for i in known}, (OFF, np.zeros(3)), 0
        lights = []
        while position < len(rows):
            beat, kinds, fading, touched = rows[position][0], set(), set(), set()
            gradient = None
            while position < len(rows) and rows[position][0] == beat:
                _, _, value, brightness, custom = rows[position]
                position += 1
                kind = 0 if value == 0 else (value - 1) % 4 + 1
                shown = colours[(value - 1) // 4] * max(0.0, brightness) if value else np.zeros(3)
                stripped = kind, shown
                paint = _rgb(custom.get("color", custom.get("_color")))
                ramp = custom.get("_lightGradient")
                ids = _ids(custom)
                show.painted += bool(paint is not None or ids or isinstance(ramp, dict))
                show.plain += bool(value and paint is None and not isinstance(ramp, dict))
                if value and paint is not None:
                    shown = paint * max(0.0, brightness)
                if value and isinstance(ramp, dict):
                    first, last = _rgb(ramp.get("_startColor")), _rgb(ramp.get("_endColor"))
                    length = _finite(ramp.get("_duration"))
                    if first is not None and last is not None and length > 0:
                        shown, gradient, kind = first, (first, last, length), ON
                for lamp in ids or known:
                    lamps[lamp] = shown
                    (fading.add if kind == FADE else fading.discard)(lamp)
                    touched.add(lamp)
                if kind != OFF:
                    kinds.add(kind)
            total = sum(lamps.values()) / len(lamps)
            alone = not any(lamps[i].any() for i in known - touched)
            # A dark light is not the same as an off light: the next transition starts from it.
            kind = (kinds.pop() if len(kinds) == 1 and alone else ON) if kinds or total.any() else OFF
            lights.append(Light(beat, lane, kind, total, stripped))
            for lamp in fading:
                lamps[lamp] = np.zeros(3)
            upcoming = rows[position][0] if position < len(rows) else math.inf
            if gradient and beat + 2 * GAP < upcoming:
                # The next event often starts exactly where a colour ramp ends, or cuts it short.
                first, last, length = gradient
                stop = min(beat + length, upcoming - GAP)
                end = first + (last - first) * min(1.0, (stop - beat) / length)
                lamps = dict.fromkeys(known, end)
                lights.append(Light(stop, lane, TRANSITION, end, stripped))
            elif fading and kind != FADE and beat + FADE_BEATS < upcoming:
                # Only some lamps faded out, so the lane as a whole dims to what is left.
                lights.append(Light(beat + FADE_BEATS, lane, TRANSITION, sum(lamps.values()) / len(lamps), stripped))
        for light, following in zip(lights, [*lights[1:], None]):
            light.after = following
        show.lights += lights
    show.lights.sort(key=lambda light: (light.beat, light.lane))
    return show


def _fit(targets, palette):
    """Best colour and brightness for each target, with the squared error that remains."""
    strength = np.clip(targets @ palette.T / (palette ** 2).sum(1), 0, MAX_BRIGHTNESS)
    error = ((targets[:, None, :] - strength[:, :, None] * palette[None]) ** 2).sum(2)
    best = error.argmin(1)
    rows = np.arange(len(targets))
    return best, strength[rows, best], error[rows, best]


def _choose(targets, weights, palette):
    """Three colours for these targets. Brightness is free, so only the direction in RGB matters."""
    for _ in range(12):
        best, _, _ = _fit(targets, palette)
        updated = palette.copy()
        for index in range(3):
            mine = best == index
            if weights[mine].sum() > 0:
                scatter = (targets[mine] * weights[mine, None]).T @ targets[mine]
                axis = np.abs(np.linalg.eigh(scatter)[1][:, -1])
                if axis.max() > 1e-6:
                    updated[index] = axis / axis.max()
        if np.allclose(updated, palette, atol=1e-4):
            break
        palette = updated
    return palette


def _timeline(costs):
    """Cheapest normal/boosted choice per beat, discouraging needless switching."""
    penalty = 0.01 * costs.sum() / len(costs) + 1e-9
    total, back = costs[0].copy(), []
    for row in costs[1:]:
        switch = total[::-1] + penalty
        back.append(np.where(switch < total, [1, 0], [0, 1]))
        total = np.minimum(total, switch) + row
    state = int(total.argmin())
    states = [state]
    for step in reversed(back):
        state = int(step[state])
        states.append(state)
    return np.array(states[::-1])


def _colours(targets, weights, slots, count):
    """Alternate between choosing two sets of three colours and when to use which."""
    spread = np.eye(3) * 0.8 + 0.2
    best = None
    halves = np.arange(count) * 2 // max(1, count)
    dominant = np.zeros((count, 3))
    np.add.at(dominant, slots, targets * weights[:, None])
    warm = (dominant[:, 0] > dominant[:, 2]).astype(int)
    for states in (np.zeros(count, int), halves, warm, np.arange(count) // 32 % 2):
        sets = np.stack([spread, spread])
        for _ in range(8):
            for state in (0, 1):
                mine = states[slots] == state
                if mine.any():
                    sets[state] = _choose(targets[mine], weights[mine], sets[state])
            costs = np.zeros((count, 2))
            for state in (0, 1):
                np.add.at(costs[:, state], slots, _fit(targets, sets[state])[2] * weights)
            updated = _timeline(costs)
            if (updated == states).all():
                break
            states = updated
        error = costs[np.arange(count), states].sum()
        if best is None or error < best[0] * 0.99:
            best = error, sets.copy(), states
    return best[1], best[2]


def _round(value):
    return round(float(value), 4)


def _write(lights, sets, states, first):
    """Ordinary light events, plus the beats at which the boosted colours switch."""
    events, boosts, active, lit, state = [], [], {}, set(), 0

    def emit(light, beat, kind, target):
        if kind == OFF:
            active.pop(light.lane, None)
            if light.lane in lit:  # Also ends a fade that is still running.
                events.append((beat, light.lane, 0, 0.0))
                lit.remove(light.lane)
            return
        lit.add(light.lane)
        # A light that starts dark takes the colour that it is about to turn into.
        visible = target if target.max() > STEP / 4 or light.after is None else light.after.target
        (index,), _, _ = _fit(visible[None], sets[state])
        colour = sets[state][index]
        strength = float(np.clip(target @ colour / (colour @ colour), 0, MAX_BRIGHTNESS))
        previous = active.get(light.lane)
        starts = light.after is not None and light.after.kind == TRANSITION
        if kind == ON and not starts and previous and previous[1] in (ON, TRANSITION) and previous[2] == state \
                and np.abs(previous[3] - colour * strength).max() < STEP:
            return
        events.append((beat, light.lane, int(index) * 4 + kind, _round(strength)))
        if kind == FADE:
            active.pop(light.lane, None)
        else:
            active[light.lane] = (light, kind, state, colour * strength)

    for light in lights:
        wanted = int(states[min(len(states) - 1, math.floor(light.beat) - first)])
        if wanted != state:
            state = wanted
            boosts.append((light.beat, bool(state)))
            # Lamps that stay on would change colour with the switch, so set them again.
            for lane, (held, *_) in sorted(active.items()):
                if lane != light.lane and held.beat < light.beat and (held.after is None or held.after.beat > light.beat):
                    moving = held.after is not None and held.after.kind == TRANSITION
                    emit(held, light.beat, TRANSITION if moving else ON, held.at(light.beat))
        emit(light, light.beat, light.kind, light.target)
    return events, boosts


def _shown(changes, times):
    """Colour of one lane at the given beats, from its (beat, kind, colour) changes."""
    beats = np.array([c[0] for c in changes])
    kinds = np.array([c[1] for c in changes] + [OFF])
    colours = np.array([c[2] for c in changes] + [np.zeros(3)])
    now = np.searchsorted(beats, times, side="right") - 1
    start, end = beats[np.maximum(now, 0)], np.append(beats, np.inf)[now + 1]
    share = np.where(kinds[now + 1] == TRANSITION, (times - start) / np.maximum(1e-9, end - start), 0)
    fade = np.where(kinds[now] == FADE, np.maximum(0, 1 - (times - start) / FADE_BEATS), 1)
    result = colours[now] * (fade * (1 - share))[:, None] + colours[now + 1] * share[:, None]
    result[(now < 0) | (kinds[now] == OFF)] = 0
    return result


def _difference(show, sets):
    """Play the original, the stripped and the redrawn lights, and compare what each lane shows."""
    first, last = show.lights[0].beat, show.lights[-1].beat + 1
    times = np.linspace(first, last, 4000)
    switches = np.array([beat for beat, _ in show.boosts])
    stripped = redrawn = 0.0
    for lane in {light.lane for light in show.lights}:
        lights = [light for light in show.lights if light.lane == lane]
        original = _shown([(light.beat, light.kind, light.target) for light in lights], times)
        plain = _shown([(light.beat, *light.stripped) for light in lights], times)
        mine = [(beat, value, strength) for beat, where, value, strength in show.events if where == lane]
        changes = []
        for beat, value, strength in mine:
            count = np.searchsorted(switches, beat, side="right")
            colour = sets[int(show.boosts[count - 1][1]) if count else 0][max(0, value - 1) // 4]
            changes.append((beat, (value - 1) % 4 + 1 if value else OFF, colour * strength))
        stripped += ((plain - original) ** 2).sum()
        redrawn += ((_shown(changes, times) - original) ** 2).sum() if changes else (original ** 2).sum()
    return np.array([stripped, redrawn]) * (last - first)


def redraw(charts, colours):
    """Convert the charts of one difficulty together, because they share one set of colours.

    `charts` are raw chart tables and `colours` their right, left and white light colours, or
    None if the map does not set any. Returns None when removing the mod data is about as good.
    The inputs are not modified.
    """
    base = FALLBACK if colours is None else np.array(colours, float)
    if any(data.get("lightColorEventBoxGroups") for data in charts):
        return None  # Group lights use the same colours and would change with them.
    shows = [read(data, base) for data in charts]
    painted = sum(show.painted for show in shows)
    plain = sum(show.plain for show in shows)
    if painted < MIN_EVENTS or (colours is None and plain > 0.1 * painted):
        return None  # The stage's own colours are unknown here, so they cannot be matched.
    # A lamp far brighter than white looks white; judge such peaks at the brightest usable level.
    for show in shows:
        for light in show.lights:
            light.target = light.target / max(1, light.target.max() / MAX_BRIGHTNESS)
    # Join the timelines, so that one fit covers every chart of this difficulty.
    offsets, start, samples = [], 0, []
    for show in shows:
        first = math.floor(show.lights[0].beat) if show.lights else 0
        offsets.append(start - first)
        own = [(math.floor(beat) - first, colour, time) for light in show.lights for beat, colour, time in light.samples()]
        samples += [(slot + start, colour, time) for slot, colour, time in own]
        start += max((slot for slot, _, _ in own), default=0) + 1
    if not samples:
        return None
    slots, targets, weights = (np.array(column) for column in zip(*samples))
    sets, states = _colours(targets, weights, slots, start)
    for show, offset in zip(shows, offsets):
        if show.lights:
            show.events, show.boosts = _write(show.lights, sets, states, -offset)
    before, after = sum(_difference(show, sets) for show in shows if show.lights)
    if not after < REQUIRED_GAIN * before:
        return None
    palette = {name + suffix: {k: _round(v) for k, v in zip("rgb", sets[state][index])}
               for state, suffix in ((0, ""), (1, "Boost")) for index, name in enumerate(PALETTE)}
    return Redrawn(palette, shows, float(before), float(after))
