# Lava workspace shader package

This directory ports the native Lava workspace renderer from [1msrc/workspace/lava/LavaShaders.hpp[0m into ordinary version-2 workspace packages. The four material variants share one GLSL implementation in [1mmaterial.glsl[0m; the two small fragment entry files call it with the mode-specific capture selection. The shared implementation preserves the native flow mapping, exact source/destination endpoint handling, material noise, and variant branches.

## Files and variants

- [1mmelt.json[0m uses [1mlava.frag[0m and the full-scene composite captures.
- [1mburn-up.json[0m uses [1mlava-burn-up.frag[0m and the full-scene plus layered before-windows, after-windows, and after-shell captures.
- [1mmaterial.glsl[0m contains the common Lava shader functions and [1mlavaMaterial[0m implementation.

Both manifests expose [1mvariant[0m (0 cooling_flow, 1 basalt_flow, 2 pahoehoe, 3 crust_plates) plus these scalar settings: [1mviscosity[0m, [1mcooling_rate[0m, [1mcrust_amount[0m, [1mglow_intensity[0m, [1mdetail_preservation[0m, [1mtrail_smear[0m, [1medge_drip[0m, [1mash_amount[0m; [1mcooling_flow_leading_bulge[0m, [1mcooling_flow_trailing_stretch[0m, [1mcooling_flow_molten_turbulence[0m; [1mbasalt_flow_crust_thickness[0m, [1mbasalt_flow_fissure_width[0m, [1mbasalt_flow_ember_visibility[0m, [1mbasalt_flow_mass_density[0m; [1mpahoehoe_rope_strength[0m, [1mpahoehoe_fold_scale[0m, [1mpahoehoe_ripple_speed[0m, [1mpahoehoe_surface_roll[0m; and [1mcrust_plates_plate_size[0m, [1mcrust_plates_plate_rigidity[0m, [1mcrust_plates_seam_glow[0m, [1mcrust_plates_plate_drift[0m, [1mcrust_plates_plate_compression[0m, [1mcrust_plates_submelt_visibility[0m. Defaults and [0,1] ranges match [1mconfig/settings.json[0m.

The common shader maps these public scalars to the same shared and variant vectors used by the native renderer. Runtime values [1mhypr_target_size[0m, [1mhypr_progress[0m, and [1mhypr_direction[0m are used directly; they are supplied by the package runtime and intentionally are not redeclared.

## Capture modes

Both packages declare [1mworkspace_capture[0m with [1mtiming: native[0m. Melt requests [1mprofile: composite[0m and binds [1msourceImage[0m / [1mdestinationImage[0m to [1mworkspace.source.composite[0m / [1mworkspace.destination.composite[0m. Burn-up requests [1mprofile: window_coverage[0m and binds the per-endpoint samplers [1msourceImage[0m, [1msourceBottom[0m, [1msourceWindows[0m and their destination counterparts to [1mafter_shell[0m, [1mbefore_windows[0m, and [1mafter_windows[0m respectively. The RGB and coverage channels use the native accumulated-capture layout, full monitor resolution, and native orientation.

Select either manifest by its absolute path in `workspace.effect`, with
`workspace.enabled = true`. These are ordinary packages, not a mode of the
native Lava renderer. The host injects the named sampler declarations.
The shared helper uses function arguments for material vectors because
`helpers` are prepended to both vertex and fragment sources.

The package candidate has offscreen RGBA8 comparisons for all four materials
and both capture modes, plus private compositor evidence. It does not replace
the native style; see the [qualification record](../../../docs/unified-runtime.md#authored-workspace-views-and-lava).

The `hashCell` hash is from David Hoskins' Hash without Sine (MIT; Copyright (c) 2014 David Hoskins). See the exact attribution and license terms in the repository's `THIRD_PARTY_NOTICES.md`.
