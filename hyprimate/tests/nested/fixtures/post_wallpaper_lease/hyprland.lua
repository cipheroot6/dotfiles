hl.monitor({output="Virtual-1", mode="1024x768@60", position="0x0", scale=1, bitdepth=8})
hl.config({
    debug={disable_logs=false}, cursor={invisible=true}, general={border_size=0},
    decoration={rounding=0, shadow={enabled=false}, blur={enabled=false}},
    animations={enabled=true}, misc={disable_hyprland_logo=true},
    render={direct_scanout=0},
})
hl.animation({leaf="layers", enabled=false})
hl.animation({leaf="fadeLayersIn", enabled=false})
hl.animation({leaf="fadeLayersOut", enabled=true, speed=25, bezier="default"})
hl.layer_rule({name="private-protected-background",
    match={["namespace"]="^hyprimate-post-wallpaper-protected$"}, no_screen_share=true})
