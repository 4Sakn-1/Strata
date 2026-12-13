"""What the checks of the feature project share.

A check is a script that tries a part of the engine out while the scene runs. Its asserts
say what the documentation of the engine promises. One that does not hold raises, which
stops the script: the director of the scene then ends the game without success.
"""

from strata import Log, Script


def close(a, b, tolerance=1e-4):
    """Whether two numbers, or two sequences of numbers such as vectors, are the same but
    for what the floats of the engine, which have 32 bits, cannot hold."""
    try:
        pairs = list(zip(a, b, strict=True))
    except TypeError:
        return abs(a - b) <= tolerance
    return all(abs(x - y) <= tolerance for x, y in pairs)


def raises(kind, function, *arguments):
    """Whether calling a function raises an exception of a kind."""
    try:
        function(*arguments)
    except kind:
        return True
    return False


class Check(Script):
    """A script that checks a part of the engine, and says when it has finished."""

    finished = False

    def finish(self):
        self.finished = True
        Log.info(f"{type(self).__name__} passed")
