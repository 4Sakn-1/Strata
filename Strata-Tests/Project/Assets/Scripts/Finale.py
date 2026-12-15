"""The last scene of the feature project."""

import contextlib

import strata
from strata import Log, Script

from Scripts.Checks import raises
from Scripts.Spark import Spark


@contextlib.contextmanager
def ending_without_success():
    """Ends the game with exit code 1 when an assert in the block does not hold: nothing else
    ends it in this scene. The assert still stops the script, and the log says what it
    found."""
    try:
        yield
    except AssertionError:
        strata.quit(1)
        raise


class Finale(Script):
    """Ends the game in the scene that the director of the features went on to once every
    check had passed: with success when what it checks holds, and without when it does not."""

    frames: int = 3

    def on_create(self):
        with ending_without_success():
            # The scene of the features has stopped, and this one runs alone. The modules of
            # the game were imported anew for it: nothing is left of what the sparks heard.
            assert strata.scenes() == [self.scene] and self.scene.time == 0
            assert self.scene.find_entity_by_name("Director") is None and Spark.heard == []
            # What the director put into the data of the game is still there.
            assert strata.game_data().get("checks passed", 0) > 0
            assert raises(ValueError, strata.quit, -1) and raises(ValueError, strata.quit, 256)
        self.left = self.frames

    def on_update(self, timestep):
        self.left -= 1
        if self.left > 0:
            return

        with ending_without_success():
            # The game ends when this frame is over, whatever scene was asked for before.
            assert strata.load_scene("Scenes/Features.stscene")
        Log.info("The features of Strata work")
        strata.quit(0)
