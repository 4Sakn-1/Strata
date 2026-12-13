"""Checks the sounds of the scene: its sources, and what hears them."""

import math

from strata import AudioListener, AudioSource, Entity

from Scripts.Checks import Check, close, raises


class AudioCheck(Check):
    """On the entity that plays the music of the scene: it pauses the music, stops it and
    starts it again, and waits for a sound that does not loop to end."""

    beeper: Entity | None = None
    ears: Entity | None = None

    def on_create(self):
        self.frames = 0
        self.music = self.entity.get_component(AudioSource)
        self.beep = self.beeper.get_component(AudioSource)

        # What the scene gives its sources and its listener.
        music, beep = self.music, self.beep
        assert music.entity == self.entity and music.clip == "Audio/Tone.wav"
        assert music.loop and music.play_on_start and not music.spatial and close(music.volume, 0.25) and music.pitch == 1
        assert beep.clip == "Audio/Tone.wav" and not beep.loop and not beep.play_on_start and beep.spatial
        assert (beep.min_distance, beep.max_distance) == (2, 12)
        listener = self.ears.get_component(AudioListener)
        assert listener.entity == self.ears and listener.pan_distance == 6 and self.scene.audio_listener == self.ears

    def on_update(self, timestep):
        if self.finished:
            return

        music, beep = self.music, self.beep
        frame = self.frames
        self.frames += 1
        if frame == 0:
            # The music plays since the scene started, and the other source does not.
            assert music.is_playing and not music.is_paused
            assert not beep.is_playing and not beep.is_paused

            music.pause()
            assert not music.is_playing and music.is_paused
            music.resume()
            assert music.is_playing and not music.is_paused
            music.stop()
            assert not music.is_playing and not music.is_paused
            # Only what was paused goes on.
            music.resume()
            assert not music.is_playing
            music.play()
            assert music.is_playing

            # Twice as fast, the beep is over in half the time of the tone, as the tests hear.
            beep.pitch = 2
            beep.play()
            assert beep.is_playing
        elif not beep.is_playing:
            # A sound that does not loop ends by itself, and one that loops goes on.
            assert not beep.is_paused and music.is_playing
            self.check_properties()
            self.finish()

    def check_properties(self):
        entity = self.scene.create_entity("Source")
        source = entity.add_component(AudioSource)
        assert source.clip == "" and (source.volume, source.pitch) == (1, 1) and not source.loop
        assert source.play_on_start and not source.spatial and (source.min_distance, source.max_distance) == (1, 20)
        # Without a clip there is nothing to play.
        source.play()
        assert not source.is_playing and not source.is_paused

        source.clip = "Audio/Tone.wav"
        source.volume = 0.5
        source.pitch = 1.5
        source.loop = True
        source.play_on_start = False
        source.spatial = True
        source.min_distance = 3
        source.max_distance = 9
        assert source.clip == "Audio/Tone.wav" and (source.volume, source.pitch) == (0.5, 1.5) and source.loop
        assert not source.play_on_start and source.spatial and (source.min_distance, source.max_distance) == (3, 9)
        source.play()
        assert source.is_playing
        source.stop()
        source.clip = None
        assert source.clip == ""
        assert raises(ValueError, setattr, source, "volume", math.nan)
        assert raises(TypeError, setattr, source, "clip", 1)

        listener = entity.add_component(AudioListener)
        assert listener.pan_distance == 10
        listener.pan_distance = 2.5
        assert listener.pan_distance == 2.5
        # The first listener of the hierarchy is the one that hears.
        assert self.scene.audio_listener == self.ears
        entity.destroy()
