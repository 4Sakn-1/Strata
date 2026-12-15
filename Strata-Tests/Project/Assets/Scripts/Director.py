"""Ends the scene of the features once its checks have finished."""

import strata
from strata import Log, Script, Text

from Scripts.Checks import Check


class Director(Script):
    """Goes on to the finale when every check of the scene has finished, and ends the game
    without success when they have not in time: a check that failed never finishes, and
    its script is gone. The text of its entity says how far the checks are."""

    checks: int = 0
    time_limit: float = 10.0
    finale: str = "Scenes/Finale.stscene"

    def on_update(self, timestep):
        scripts = [entity.script for entity in self.scene.entities]
        finished = [script for script in scripts if isinstance(script, Check) and script.finished]
        text = self.entity.get_component(Text)
        if text is not None:
            text.text = f"{len(finished)} of {self.checks} checks passed"

        if len(finished) == self.checks:
            Log.info(f"All {self.checks} checks of the features passed")
            # The finale reads it after the modules of the game were imported anew.
            strata.game_data()["checks passed"] = len(finished)
            if not strata.load_scene(self.finale):
                Log.error(f"The game cannot go on to its finale, {self.finale}")
                strata.quit(1)
        elif self.scene.time > self.time_limit:
            waiting = sorted(type(script).__name__ for script in scripts if isinstance(script, Check) and not script.finished)
            failed = self.checks - len(finished) - len(waiting)
            message = f"Only {len(finished)} of the {self.checks} checks of the features passed"
            if waiting:
                message += f"; still running: {', '.join(waiting)}"
            if failed:
                message += f"; {failed} failed, as the log says above"
            Log.error(message)
            strata.quit(1)
