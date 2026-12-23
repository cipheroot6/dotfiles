# Contributing

Thanks for helping improve Hyprimate! Bug reports, fixes, documentation, and focused feature proposals are welcome.

## Before you start

- For bugs, include your Hyprland version, steps to reproduce, and relevant logs or screenshots.
- For larger changes, open an issue first to discuss the approach.
- Keep changes focused and follow the existing code and documentation style.

## Build and check

Hyprimate builds against your installed Hyprland. See [Requirements](https://github.com/JustinBacher/hyprimate/wiki/Requirements) in the Wiki for dependencies. For development, enable tests and use the project’s development tool:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
python3 tools/dev.py check
```

`python3 tools/dev.py check` runs the fast formatting check, build, and tests. Run the checks relevant to your change; visual or animation changes should also be inspected in a compositor when practical. Do not run an instrumented plugin in your regular Hyprland session; use the standalone tests or a disposable nested compositor.

If you change `config/settings.json` or its generator, build the `update-config` target and include refreshed generated files. To also regenerate the Wiki's `Configuration-Reference.md` and per-animation option tables, run `python3 tools/generate_config.py --wiki /path/to/hyprimate.wiki` (or configure CMake with `-DHYPRIMATE_WIKI_DIR=/path/to/hyprimate.wiki`). See [development tooling](tools/dev/README.md) for more detail.

## Pull requests

- Explain what changed and why, and link any related issue.
- Mention the checks you ran and any known limitations.
- Include screenshots or recordings for visible changes when useful.
- Keep generated files and unrelated changes out of the pull request.

Code may be AI-assisted, but contributors are responsible for understanding, reviewing, and validating everything they submit. See the [AI policy](AI%20POLICY.md).
