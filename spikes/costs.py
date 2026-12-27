# Spike: what MicroPython's building blocks cost on Panos, in microseconds each, to explain spikes/robots.py's rate.
# Each is timed over N runs of a loop, less the empty loop. Timing by OSWORD 1, the host's centisecond clock.

import math
import beeb

_clock = bytearray(5)


def centiseconds():
    beeb.osword(1, _clock)
    return _clock[0] | _clock[1] << 8 | _clock[2] << 16


N = 2000


class Thing:
    def __init__(self):
        self.x = 1.5
        self.n = 3

    def method(self):
        return self.n


def time_empty():
    for i in range(N):
        pass


def time_int_add():
    a = 3
    for i in range(N):
        b = a + i


def time_float_add():
    a = 1.5
    for i in range(N):
        b = a + 2.25


def time_float_mul():
    a = 1.5
    for i in range(N):
        b = a * 2.25


def time_float_div():
    a = 1.5
    for i in range(N):
        b = a / 2.25


def time_sqrt():
    a = 2.0
    for i in range(N):
        b = math.sqrt(a)


def time_atan2():
    for i in range(N):
        b = math.atan2(0.5, 0.75)


def time_cos():
    for i in range(N):
        b = math.cos(0.5)


def time_attribute():
    t = Thing()
    for i in range(N):
        b = t.n


def time_float_attribute_add():
    t = Thing()
    for i in range(N):
        t.x = t.x + 0.5


def time_method():
    t = Thing()
    for i in range(N):
        b = t.method()


def time_function():
    def f(a):
        return a
    for i in range(N):
        b = f(i)


def time_global():
    for i in range(N):
        b = N


def time_tuple():
    for i in range(N):
        b = (i, i, i, i)


def time_list_append():
    for i in range(N):
        b = []
        b.append(i)


def time_compare_float():
    a = 1.5
    for i in range(N):
        b = a < 2.5


def time_min_max():
    a = 1.5
    for i in range(N):
        b = max(-1.0, min(1.0, a))


TESTS = (time_empty, time_int_add, time_global, time_attribute, time_function, time_method, time_tuple,
         time_list_append, time_float_add, time_float_mul, time_float_div, time_compare_float, time_float_attribute_add,
         time_min_max, time_sqrt, time_cos, time_atan2)

# Functions have no __name__ in the core build
NAMES = ("empty", "int add", "global", "attribute", "function call", "method call", "tuple of 4", "list and append",
         "float add", "float multiply", "float divide", "float compare", "float attribute add", "min and max",
         "math.sqrt", "math.cos", "math.atan2")

empty = None
for test in TESTS:
    start = centiseconds()
    test()
    elapsed = centiseconds() - start
    if empty is None:
        empty = elapsed
        print("%-26s %6d us a loop" % ("empty loop", elapsed * 10000 // N))
    else:
        print("%-26s %6d us" % (NAMES[TESTS.index(test)], (elapsed - empty) * 10000 // N))
