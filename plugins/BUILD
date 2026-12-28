plugin_repo(
    name = "cc",
    plugin = "cc-rules",
    revision = "v0.7.3",
)

plugin_repo(
    name = "python",
    plugin = "python-rules",
    revision = "v2.0.1",
)

plugin_repo(
    name = "zig",
    owner = "becomeliminal",
    plugin = "zig-rules",
    revision = "v0.1.2",
)

# This checkout as ///cuda, the name by which the BUILD file of a target with a
# repo subincludes the rules.
subrepo(
    name = "cuda",
    path = "",
    plugin = True,
)
