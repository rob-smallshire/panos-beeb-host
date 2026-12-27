# Spike: how fast can MicroPython on the 32016 run a Class Warfare arena?
#
# Robots are classes with a think(me, seen) method, called once a tick. `me` is the robot's own state, read-only
# in spirit, and its orders for this tick, which think sets: turn (degrees, at most 10 a tick), throttle (-1 to 1),
# radar (the direction to point the radar, degrees), and fire (bullet power 0 to 3, 0 for none). `seen` lists what
# the radar saw last tick, as (bearing, distance, heading, speed) of each robot in its 20-degree cone.
#
# The arena moves the robots and bullets, does the radar, and finds hits. Prints, for 2, 4 and 8 robots, ticks a
# second, and how much of the time the robots' own thinking took.
#
# Runs on Panos (timing by OSWORD 1, the host's centisecond clock), and on a host build, timed by time.ticks_ms
# if it has it.

import math

try:
    import beeb

    _clock = bytearray(5)

    def centiseconds():
        beeb.osword(1, _clock)
        return _clock[0] | _clock[1] << 8 | _clock[2] << 16
except ImportError:
    try:
        import time

        def centiseconds():
            return time.ticks_ms() // 10
    except ImportError:
        def centiseconds():         # no clock: time the whole run from outside
            return 0


ARENA = 1000.0
ROBOT_RADIUS = 18.0
MAX_TURN = 10.0
MAX_SPEED = 8.0
BULLET_SPEED = 20.0
RADAR_HALF_WIDTH = 10.0
RADAR_RANGE = 700.0
GUN_COOL = 10                   # ticks between shots
DEGREES = 180.0 / math.pi


def normalise(angle):
    """An angle in degrees, between -180 and 180"""
    while angle > 180.0:
        angle -= 360.0
    while angle <= -180.0:
        angle += 360.0
    return angle


def bearing_to(x0, y0, x1, y1):
    return math.atan2(y1 - y0, x1 - x0) * DEGREES


class Random:
    """A small linear congruential generator, so that every run is the same"""

    def __init__(self, seed):
        self.state = seed

    def next(self):
        self.state = (self.state * 1103515245 + 12345) & 0x7FFFFFFF
        return self.state

    def uniform(self, low, high):
        return low + (high - low) * (self.next() & 0xFFFF) / 65536.0


# ---------------------------------------------------------------------------------------------------------------
# The robots: what a player might write.


class Spinner:
    """Drives in a circle, sweeping its radar ahead, and fires at whatever it sees"""

    def think(self, me, seen):
        me.turn = 4.0
        me.throttle = 1.0
        me.radar = me.heading
        if seen:
            me.fire = 1.0


class WallCrawler:
    """Runs round the walls anticlockwise, with its radar on the middle of the arena"""

    MARGIN = 60.0

    def __init__(self):
        self.corner = 0

    def think(self, me, seen):
        targets = ((self.MARGIN, self.MARGIN), (ARENA - self.MARGIN, self.MARGIN),
                   (ARENA - self.MARGIN, ARENA - self.MARGIN), (self.MARGIN, ARENA - self.MARGIN))
        tx, ty = targets[self.corner]
        if abs(tx - me.x) + abs(ty - me.y) < 40.0:
            self.corner = (self.corner + 1) % 4
        wanted = bearing_to(me.x, me.y, tx, ty)
        me.turn = normalise(wanted - me.heading)
        me.throttle = 1.0
        me.radar = bearing_to(me.x, me.y, ARENA / 2, ARENA / 2)
        if seen:
            nearest = min(seen, key=lambda s: s[1])
            me.radar = nearest[0]
            me.fire = 2.0 if nearest[1] < 300.0 else 1.0


class Tracker:
    """Sweeps its radar until it finds a robot, then holds it in the beam, turns to it, and fires when lined up"""

    def __init__(self):
        self.sweep = 0.0
        self.lost = 0

    def think(self, me, seen):
        if seen:
            self.lost = 0
            bearing, distance, heading, speed = min(seen, key=lambda s: s[1])
            self.sweep = bearing
            me.radar = bearing
            error = normalise(bearing - me.heading)
            me.turn = error
            me.throttle = 0.5 if distance > 200.0 else -0.5
            if abs(error) < 5.0:
                me.fire = 3.0 if distance < 250.0 else 1.5
        else:
            self.lost += 1
            self.sweep = normalise(self.sweep + 2 * RADAR_HALF_WIDTH)
            me.radar = self.sweep
            me.turn = 3.0
            me.throttle = 0.7


class Sniper:
    """Keeps its distance, remembers each robot's recent track, and fires where a bullet will meet its target,
    solving the quadratic for the meeting time"""

    HISTORY = 8

    def __init__(self):
        self.tracks = []        # (x, y, heading, speed) seen, most recent last
        self.sweep = 0.0
        self.direction = 1.0

    def think(self, me, seen):
        if not seen:
            self.sweep = normalise(self.sweep + 2 * RADAR_HALF_WIDTH)
            me.radar = self.sweep
            me.turn = 2.0 * self.direction
            me.throttle = 0.6
            return
        bearing, distance, heading, speed = min(seen, key=lambda s: s[1])
        self.sweep = bearing
        me.radar = bearing
        tx = me.x + distance * math.cos(bearing / DEGREES)
        ty = me.y + distance * math.sin(bearing / DEGREES)
        self.tracks.append((tx, ty, heading, speed))
        if len(self.tracks) > self.HISTORY:
            self.tracks.pop(0)
        # The target's velocity, averaged over its track
        vx = sum(s * math.cos(h / DEGREES) for _, _, h, s in self.tracks) / len(self.tracks)
        vy = sum(s * math.sin(h / DEGREES) for _, _, h, s in self.tracks) / len(self.tracks)
        # When does a bullet from here meet it? |target + v t - me| = BULLET_SPEED t
        dx, dy = tx - me.x, ty - me.y
        a = vx * vx + vy * vy - BULLET_SPEED * BULLET_SPEED
        b = 2.0 * (dx * vx + dy * vy)
        c = dx * dx + dy * dy
        discriminant = b * b - 4.0 * a * c
        if discriminant >= 0.0 and a != 0.0:
            t = (-b - math.sqrt(discriminant)) / (2.0 * a)
            if t < 0.0:
                t = (-b + math.sqrt(discriminant)) / (2.0 * a)
            aim = bearing_to(me.x, me.y, tx + vx * t, ty + vy * t)
        else:
            aim = bearing
        error = normalise(aim - me.heading)
        me.turn = error
        if abs(error) < 3.0:
            me.fire = 2.0
        # Circle the target at a distance, switching direction now and then
        if distance < 300.0:
            me.throttle = -0.8
        else:
            me.throttle = 0.8
        if me.energy < 30.0:
            self.direction = -self.direction


# ---------------------------------------------------------------------------------------------------------------
# The arena.


class State:
    """A robot's body, which the arena owns, and the orders its think method gives"""

    def __init__(self, brain, x, y, heading):
        self.brain = brain
        self.x = x
        self.y = y
        self.heading = heading
        self.speed = 0.0
        self.energy = 100.0
        self.gun_heat = 0
        self.radar_heading = heading
        self.seen = []
        self.turn = self.throttle = self.fire = 0.0
        self.radar = heading


class Bullet:
    def __init__(self, owner, x, y, heading, power):
        self.owner = owner
        self.x = x
        self.y = y
        self.dx = BULLET_SPEED * math.cos(heading / DEGREES)
        self.dy = BULLET_SPEED * math.sin(heading / DEGREES)
        self.power = power


class Arena:
    def __init__(self, brains, seed=1):
        random = Random(seed)
        self.robots = [State(brain, random.uniform(100.0, ARENA - 100.0), random.uniform(100.0, ARENA - 100.0),
                             random.uniform(-180.0, 180.0)) for brain in brains]
        self.bullets = []
        self.think_cs = 0
        self.hits = 0

    def tick(self):
        robots = [r for r in self.robots if r.energy > 0.0]
        # The robots think
        start = centiseconds()
        for r in robots:
            r.turn = r.throttle = r.fire = 0.0
            r.radar = r.radar_heading
            r.brain.think(r, r.seen)
        self.think_cs += centiseconds() - start
        # They act
        for r in robots:
            turn = max(-MAX_TURN, min(MAX_TURN, r.turn))
            r.heading = normalise(r.heading + turn)
            r.speed = MAX_SPEED * max(-1.0, min(1.0, r.throttle))
            r.x = max(ROBOT_RADIUS, min(ARENA - ROBOT_RADIUS, r.x + r.speed * math.cos(r.heading / DEGREES)))
            r.y = max(ROBOT_RADIUS, min(ARENA - ROBOT_RADIUS, r.y + r.speed * math.sin(r.heading / DEGREES)))
            r.radar_heading = normalise(r.radar)
            if r.gun_heat > 0:
                r.gun_heat -= 1
            elif r.fire > 0.0:
                power = min(3.0, r.fire)
                self.bullets.append(Bullet(r, r.x, r.y, r.heading, power))
                r.energy -= power
                r.gun_heat = GUN_COOL
        # The radar: what each robot's cone holds, for next tick
        for r in robots:
            seen = []
            for other in robots:
                if other is r:
                    continue
                dx, dy = other.x - r.x, other.y - r.y
                distance = math.sqrt(dx * dx + dy * dy)
                if distance > RADAR_RANGE:
                    continue
                bearing = math.atan2(dy, dx) * DEGREES
                if abs(normalise(bearing - r.radar_heading)) <= RADAR_HALF_WIDTH:
                    seen.append((bearing, distance, other.heading, other.speed))
            r.seen = seen
        # The bullets
        flying = []
        for b in self.bullets:
            b.x += b.dx
            b.y += b.dy
            if not (0.0 <= b.x <= ARENA and 0.0 <= b.y <= ARENA):
                continue
            for r in robots:
                if r is not b.owner and abs(r.x - b.x) < ROBOT_RADIUS and abs(r.y - b.y) < ROBOT_RADIUS:
                    r.energy -= 4.0 * b.power
                    b.owner.energy += 3.0 * b.power
                    self.hits += 1
                    break
            else:
                flying.append(b)
        self.bullets = flying


KINDS = (Spinner, WallCrawler, Tracker, Sniper)
TICKS = 100


def trial(count):
    arena = Arena([KINDS[i % len(KINDS)]() for i in range(count)], seed=count)
    start = centiseconds()
    for _ in range(TICKS):
        arena.tick()
    elapsed = centiseconds() - start
    alive = sum(1 for r in arena.robots if r.energy > 0.0)
    print("%d robots: %d ticks in %d cs, %.1f ticks a second; thinking %d%%; %d hits, %d alive, %d bullets flying"
          % (count, TICKS, elapsed, TICKS * 100.0 / max(1, elapsed), 100 * arena.think_cs // max(1, elapsed),
             arena.hits, alive, len(arena.bullets)))


for count in (2, 4, 8):
    trial(count)
