<div align="center">

# ✨ hyprimate

**Make your desktop feel alive again.**<br>
Tactile, GPU-rendered physics and expressive window & workspace animations for [Hyprland](https://hyprland.org/).

Windows flow like liquid, drape like silk, crumple like paper, scatter into creatures, dissolve into smoke, burst like soap bubbles, and burn away. Workspaces spin, wrap into 3D cubes, turn into planets, and melt into lava.

<br>

[![Hyprland 0.57](https://img.shields.io/badge/Hyprland-0.57-58E1FF?logo=hyprland&logoColor=white&style=for-the-badge)](https://hyprland.org/)
[![Wiki Docs](https://img.shields.io/badge/Docs-Wiki-8A5CF5?logo=gitbook&logoColor=white&style=for-the-badge)](https://github.com/JustinBacher/hyprimate/wiki)
[![Checks](https://img.shields.io/github/actions/workflow/status/JustinBacher/hyprimate/dev-check.yml?branch=main&label=checks&style=for-the-badge)](https://github.com/JustinBacher/hyprimate/actions/workflows/dev-check.yml)
[![Stars](https://img.shields.io/github/stars/JustinBacher/hyprimate?style=for-the-badge&color=f5c2e7)](https://github.com/JustinBacher/hyprimate/stargazers)
[![License: Apache 2.0](https://img.shields.io/badge/Apache%202.0-D22128?style=for-the-badge)](LICENSE)

<br>

[Window Animations](#-window-animations) · [Workspace Transitions](#-workspace-transitions) · [Getting Started](#-getting-started) · [Customize](#-make-it-yours) · [Build Your Own](#-you-can-make-your-own-animations-too) · [Coming Soon](#-coming-soon) · [Wiki](https://github.com/JustinBacher/hyprimate/wiki)

</div>

---

## 🪟 Window Animations

Pick a style and your windows bring it to life when they **open**, **move**, and **close**—each phase individually toggleable. Click any animation for its Wiki guide and options.

<table>
  <thead>
    <tr>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Liquid">💧 Liquid</a> <sub>(default)</sub></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Cloth">🧵 Cloth</a></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Paper">📄 Paper</a></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Swarm">🕷️ Swarm</a></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Bubble">🫧 Bubble</a></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Smoke">💨 Smoke</a></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Construction">🏗️ Construction</a> <sub>(exp.)</sub></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Burn">🔥 Burn</a> <sub>(WIP)</sub></th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Liquid"><img src="docs/media/previews/liquid.webp" width="240" height="135" alt="Liquid style: windows flow and stretch as they open, move and close"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Cloth"><img src="docs/media/previews/cloth.webp" width="240" height="135" alt="Cloth style: windows drape and ripple like a curtain"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Paper"><img src="docs/media/previews/paper.webp" width="240" height="135" alt="Paper style: a window unfolds as it opens and crumples into a ball as it closes"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Swarm"><img src="docs/media/previews/swarm.webp" width="240" height="135" alt="Swarm style: windows break into a swarm of creatures and reassemble"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Bubble"><img src="docs/media/previews/bubble.webp" width="240" height="135" alt="Bubble style: a window forms out of small bubbles and later bursts"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Smoke"><img src="docs/media/previews/smoke.webp" width="240" height="135" alt="Smoke style: windows turn into drifting smoke and re-form"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Construction"><img src="docs/media/previews/construction.webp" width="240" height="135" alt="Construction style: a tiny crew builds, moves and clears away windows"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Burn">🔥<br><b>Preview coming soon</b><br><sub>Work in progress</sub></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
    </tr>
  </tbody>
</table>

<p align="center"><sub>← Scroll horizontally to browse all styles · Click any preview for its Wiki page →</sub></p>

## 🌌 Workspace Transitions

Optional and off by default—switch them on whenever you want your whole desktop to move with you.

<table>
  <thead>
    <tr>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Rotation">🎡 Rotation</a></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Cube">🧊 Cube</a></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Planet-Hop">🪐 Planet Hop</a> <sub>(WIP)</sub></th>
      <th align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Lava">🌋 Lava</a> <sub>(WIP)</sub></th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Rotation"><img src="docs/media/previews/rotation.webp" width="240" height="135" alt="Rotation transition: workspaces turn like a wheel"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Cube"><img src="docs/media/previews/cube.webp" width="240" height="135" alt="Cube transition: workspaces turn on a 3D cube, then inside a room"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Planet-Hop"><img src="docs/media/previews/planet-hop.webp" width="240" height="135" alt="Planet Hop transition: the camera flies between workspaces shown as planets"></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
      <td align="center" width="240"><a href="https://github.com/JustinBacher/hyprimate/wiki/Lava">🌋<br><b>Preview coming soon</b><br><sub>Work in progress</sub></a><br><sub>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</sub></td>
    </tr>
  </tbody>
</table>

<p align="center"><sub>← Scroll horizontally to browse transitions · Click any preview for its Wiki page →</sub></p>

---

## 💬 What People Are Saying

> Compiz is back baby
>
> — [u/Tomrikersgoatee](https://www.reddit.com/r/unixporn/comments/1y3ilpg/comment/19t2p90ustked/)

> I'm a KDE Plasma guy but this is incredible! Love how smooth these look, the transitions especially
>
> — [u/OverTheTop123](https://www.reddit.com/r/unixporn/comments/1y3ilpg/comment/19t2nveg999c5/)

> Thanks for sharing a great project like this, been waiting and hoping something like this came along. But gd brah, this does 100x what I was imagining. Great work and thanks again!
>
> — [u/s0ulslack](https://www.reddit.com/r/unixporn/comments/1y3ilpg/comment/19t5klmjcw03m/)

> "Why the fuck would I switch to Linux"
>
> > video of windows going all FLIBBITYFLOOBITY n whatnot
>
> "Sold."
>
> — [u/Giga-Cat](https://www.reddit.com/r/unixporn/comments/1y3ilpg/comment/19t3ouh4vkdj4/)

<sub>[Join the discussion on r/unixporn →](https://www.reddit.com/r/unixporn/comments/1y3ilpg/hyprland_hyprimate_animations_plugin/)</sub>

---

## 🚀 Getting Started

Hyprimate targets **Hyprland 0.57+** with the Lua config. Pick your setup and jump right in:

### Install with `hyprpm`

```sh
hyprpm update
hyprpm add https://github.com/JustinBacher/hyprimate
hyprpm enable hyprimate
hyprpm reload
```

Load it on login in your Hyprland Lua config:

```lua
hl.on("hyprland.start", function()
    hl.exec_cmd("hyprpm reload -n")
end)
-- Optional, if using Hyprland's permission system:
-- hl.permission("/usr/(bin|local/bin)/hyprpm", "plugin", "allow")
```

### Install with Nix

Add the flake and follow your Hyprland input so builds stay matched:

```nix
inputs = {
  hyprland.url = "github:hyprwm/Hyprland/v0.57.2";
  hyprimate = {
    url = "github:JustinBacher/hyprimate";
    inputs.hyprland.follows = "hyprland";
  };
};
```

```nix
# Home Manager
wayland.windowManager.hyprland.plugins = [
  inputs.hyprimate.packages.${pkgs.stdenv.hostPlatform.system}.hyprimate
];
```

<details>
<summary><b>📦 Wait—what do I need installed first?</b> (Requirements by distro)</summary>

Hyprimate compiles against **Hyprland 0.57+** with a **C++26 compiler** (GCC 16+ or Clang 19+).

* **Arch / CachyOS / EndeavourOS / Manjaro:** `sudo pacman -S --needed hyprpm git ninja pkgconf gcc libpng nlohmann-json`
* **Debian unstable / testing:** `sudo apt install hyprland-dev git cmake meson cpio ninja-build pkg-config g++ libpng-dev nlohmann-json3-dev`
* **NixOS:** Nothing extra—use the flake above.
* **openSUSE Tumbleweed / Fedora / Ubuntu / others:** See the full **[Requirements](https://github.com/JustinBacher/hyprimate/wiki/Requirements)** page on the Wiki.

</details>

<details>
<summary><b>🛠️ Prefer building from source?</b></summary>

```sh
git clone https://github.com/JustinBacher/hyprimate && cd hyprimate
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=OFF
cmake --build build --target hyprimate
hyprctl plugin load "$PWD/build/hyprimate.so"
```

See **[Getting Started](https://github.com/JustinBacher/hyprimate/wiki/Getting-Started)** in the Wiki for auto-loading a manual build and installing bundled shader packages.

</details>

> [!IMPORTANT]
> Plugins match your exact Hyprland build—after updating Hyprland, run `hyprpm update` (or rebuild your flake) to stay in sync.

---

## 🎨 Make It Yours

> [!TIP]
> Disable Hyprland's built-in wobble (`decoration = { wobble = { enabled = false } }`) so it doesn't clash with Hyprimate.

<details>
<summary><b>🎛️ Can I customize the animations?</b></summary>

Yes! Every animation has sensible defaults, and you can tweak as little or as much as you want under `plugin.hyprimate`:

```lua
hl.config({
    decoration = { wobble = { enabled = false } },
    plugin = {
        hyprimate = {
            window = {
                style = "cloth",
                options = { cloth = { strength = 1.0, flutter = 0.8 } },
            },
            workspace = { enabled = true, style = "cube" },
        },
    },
})
```

* **[Configuration Guide](https://github.com/JustinBacher/hyprimate/wiki/Configuration-Guide)** — approachable recipes, style index, and per-phase overrides
* **[Configuration Reference](https://github.com/JustinBacher/hyprimate/wiki/Configuration-Reference)** — every setting, default, and range

</details>

<details>
<summary><b>🎚️ Can I turn off just opening, closing, or dragging?</b></summary>

Keep the parts you love and leave the rest to Hyprland:

```lua
window = {
    open     = { enabled = false },  -- windows appear normally
    close    = { enabled = true },   -- keep the fun close animation
    movement = { enabled = false },  -- drag windows normally
},
```

You can also override speed (`duration` in ms) or style parameters per phase—see the **[Configuration Guide](https://github.com/JustinBacher/hyprimate/wiki/Configuration-Guide#how-shared-vs-per-animation-settings-work)**.

</details>

<details>
<summary><b>🔧 Something acting weird?</b></summary>

* **Nothing animates?** Run `hyprctl plugin list` (if `hyprimate` is missing, run `hyprpm reload`).
* **"Unknown option" errors right after install?** Load the plugin once with `hyprpm reload`, then reload your config.
* **Windows wobble twice?** Set `decoration = { wobble = { enabled = false } }`.
* **Upgrading from `liquid-glass` or older configs?** Keys now live under `plugin:hyprimate:*` and durations are in milliseconds.

Full fixes and diagnostics live in **[Troubleshooting](https://github.com/JustinBacher/hyprimate/wiki/Troubleshooting)**.

</details>

---

## ⚡ You Can Make Your Own Animations, Too!

Don't see the effect in your head yet? Hyprimate lets you author custom **window**, **workspace**, and **live shader wallpaper** effects using GLSL shaders, portable GPU compute, and WebAssembly—or try bundled examples straight out of the box.

> [!TIP]
> Ready to experiment? **[Build it →](https://github.com/JustinBacher/hyprimate/wiki/Custom-Effects)** *(see also [`examples/shaders/`](examples/shaders/))*

> [!WARNING]
> Custom effect packages are trusted GPU code and are not sandboxed. Only run packages you wrote or trust.

---

## 🔮 Coming Soon

> [!NOTE]
> These are exciting ideas on the horizon, not promises or release timelines.

* 🖥️ **More compositors & desktops** — KDE Plasma, GNOME, Niri, and beyond *(each requires a deeper, custom integration due to its compositor APIs and limitations)*
* 🖱️ **Mouse & cursor animations** — reactive trails and physics right at your pointer
* 🖼️ **Window border animations** — dynamic borders that move and react with your windows
* ✨ **More animation styles** — fresh physics, materials, and workspace transitions

---

## 💡 Inspired By

Hyprimate stands on the shoulders of two iconic projects that proved desktop compositors can be joyful, playful, and wildly expressive:

* [**Compiz**](https://github.com/compiz-reloaded/compiz) — The pioneer that made a generation fall in love with wobbly windows and 3D desktop cubes.
* [**Burn My Windows**](https://github.com/Schneegans/Burn-My-Windows) — Simon Schneegans' creative showcase of theatrical window effects that kept expressive desktop animations thriving.

---

## 🙌 Contributors

Huge thanks to everyone helping shape Hyprimate!

<table>
  <tr>
    <td align="center" width="130">
      <a href="https://github.com/mrl00">
        <img src="https://avatars.githubusercontent.com/u/20567101?v=4&s=96" width="64" alt="mrl00"><br>
        <sub><b>mrl00</b></sub>
      </a>
    </td>
    <td align="center" width="130">
      <a href="https://github.com/Originalwhite">
        <img src="https://avatars.githubusercontent.com/u/134223056?v=4&s=96" width="64" alt="Originalwhite"><br>
        <sub><b>Originalwhite</b></sub>
      </a>
    </td>
  </tr>
</table>

Want to jump in? Bug reports, animation ideas, custom shaders, and PRs are welcome! See [CONTRIBUTING.md](CONTRIBUTING.md) and our [AI Policy](AI%20POLICY.md) *(code generation is AI-assisted, human-reviewed)*.

---

## 📚 Docs & License

* **User Docs:** [Hyprimate Wiki](https://github.com/JustinBacher/hyprimate/wiki) ([Getting Started](https://github.com/JustinBacher/hyprimate/wiki/Getting-Started) · [Configuration Guide](https://github.com/JustinBacher/hyprimate/wiki/Configuration-Guide) · [Custom Effects](https://github.com/JustinBacher/hyprimate/wiki/Custom-Effects) · [Troubleshooting](https://github.com/JustinBacher/hyprimate/wiki/Troubleshooting))
* **SDK & Internals:** [Shader ABI](docs/shaders.md) · [GPU Compute ABI](docs/compute.md) · [WASM ABI](docs/wasm-effects.md) · [Package SDK](sdk/README.md) · [ADRs](docs/adr/) · [Glossary](CONTEXT.md) · [Dev Tooling](tools/dev/README.md)
* **License:** Code and docs are licensed under [Apache 2.0](LICENSE) ([NOTICE](NOTICE)). Bundled artwork and demo previews are **not** covered—see [CREDITS.md](CREDITS.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## 📈 Star History

<a href="https://www.star-history.com/?repos=justinbacher%2Fhyprimate&type=date&legend=top-left">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/chart?repos=justinbacher/hyprimate&type=date&theme=dark&legend=top-left" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/chart?repos=justinbacher/hyprimate&type=date&theme=light&legend=top-left" />
   <img alt="Star History Chart" src="https://api.star-history.com/chart?repos=justinbacher/hyprimate&type=date&legend=top-left" />
 </picture>
</a>
