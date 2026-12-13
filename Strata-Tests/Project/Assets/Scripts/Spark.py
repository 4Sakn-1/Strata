"""The script of the prefab of the feature project."""

from strata import CircleRenderer, Script


class Spark(Script):
    """A spark that rises, fades and goes out, and tells what it heard of."""

    speed: float = 1.0
    lifetime: float = 0.25

    # What the sparks of the scene that runs have heard of, in order.
    heard = []

    def on_create(self):
        self.age = 0.0
        Spark.heard.append("create")

    def on_update(self, timestep):
        self.age += timestep
        transform = self.entity.transform
        transform.position = transform.position + (0, self.speed * timestep, 0)
        circle = self.entity.get_component(CircleRenderer)
        circle.color = circle.color.with_w(max(0.0, 1 - self.age / self.lifetime))
        if self.age >= self.lifetime:
            self.entity.destroy()

    def on_destroy(self):
        Spark.heard.append("destroy")
