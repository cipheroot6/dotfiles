# hyprimate domain glossary

**Window animation**: everything one window does, from its opening, through any movement, to the end of its close, as one continuous state. It may outlive the window: once the window is gone, its close carries on from wherever the animation was (mid-settle, mid-opening) until it finishes.
_Avoid_: live (as opposed to closing), lifecycle, phase.

**Movement**: deformation of a window while it is dragged or moved. Independent of opening and closing.

**Transition**: a window's open or close animation. Each direction (open, close) has its own **Transition settings**: enabled, style, and the per-style options; a few settings exist for only one direction.
_Avoid_: phase (reserved for the paper crumple's internal progress).

**Style**: the one material a user picks for all window animation: liquid, paper, cloth, swarm, or bubble. Movement, open, and close all follow it; each can still be switched off on its own. Paper has no movement animation, so its windows move undeformed.
_Avoid_: mode, material (as separate per-direction choices).

**Workspace transition**: a monitor-scoped animation between complete Hyprland workspace
compositions. It includes wallpaper, layers, windows and their effects, and is independent of every
window's open, close and movement animation. Reversals preserve the transition's motion; requests
for another workspace coalesce into the next turn rather than cutting the current one short.

**Workspace style**: the spatial effect selected for workspace transitions. It has its own enabled
state, style selection and options; it does not change the window **Style**. Rotation is the first;
more are planned.

**Rotation** (workspace): adjacent workspace compositions turned rigidly, at unchanged scale, about
one pivot below the monitor, like neighbouring spokes of a wheel: the outgoing workspace turns away
as the incoming one turns in. The wedge between them is the **gap**, filled according to the gap
fill style.

**Sheet**: the window drawn as a lit, folding surface in 3D. Paper and cloth are the sheet styles; liquid is not.

**Pop-out**: a liquid open; the window emerges from a screen edge.

**Drain**: a liquid close; the window sinks into a screen edge, optionally ending in a **splash**.

**Crease memory**: a bend that stays in a sheet after the load that made it is released; during opening it relaxes as the paper is pulled flat.

**Bubble**: a window's soap-film surface. Opening grows the window bubble out of a raft of small bubbles; closing ruptures the window's film where it is.

**Transmission** (bubble): the desktop seen through an opening or moving film, including wallpaper and windows behind it. The window's own image returns continuously as the film settles.

**Interference** (bubble): the film's shifting colours, produced by its changing thickness and viewing angle. Curved edges reflect more strongly while the centre remains clear, independent of whether the outline is circular or window-shaped.

**Bubble formation**: the opening, as air blown into soapy liquid under the window's place. Small bubbles surface at irregular moments, ride the liquid's flow, cling together, coalesce (conserving their air) and burst as their films drain; they hold the stage for about the first half. Air then goes into the bubble over the inlet, which grows by inflation and by swallowing neighbours until it becomes the window bubble. Window-edge contact starts flattening the main bubble's rounded ends and accelerates inflation into the free space, without speeding up the settling oscillator. Small bubbles are pushed aside, slide along it, merge into it or burst, and can linger outside the window's edges after it lands.

**Foam** (bubble): a raft of small bubbles on a liquid, simulated together: contact, adhesion, coalescence, drainage, rupture and the liquid's flow. Opening companions are a foam; movement's bubbles are meant to become one.

**Small bubble** (bubble): one material for every bubble smaller than the window bubble. A clear film around air: it neither lenses nor tints what lies behind it, its outline comes from grazing reflection, and its colour from its own film thickness. Detail its projected size cannot resolve is filtered, not removed.

**Landing** (bubble): the window bubble reaching the window's shape and position while its companions may still remain.

**Rupture**: holes that open at thinning (black-film) spots and grow at constant speed until their rims have consumed a membrane; never a reversed inflation.

**Rim**: the liquid thread at a hole's edge. It gathers the retracting film and sheds ligaments that pinch off into droplets.

**Aureole**: the band of film ahead of a rim that is being drawn into it; content visibly compresses there before the rim consumes it.

**Glass bead**: a droplet that reached the screen glass. It stays at its screen position and evaporates independently of the window.

**Drag** (bubble): the lag of a moving bubble's trailing film behind its leading edge, as a displacement. It bows the trailing side out, overshoots forward when the window stops, and is the same state across movement, the end of an opening and the start of a close.

**Round-up** (bubble): a moving window's film contracting from its rectangle toward its moving shape (pillow, ellipse or disc), content and all, as far as its speed asks, and spreading back out when it rests. One continuous, interruptible state, never a played sequence; it is drawn only and never resizes the client.

**Carry** (bubble): how far a window's film is drawn from the window itself while it follows a layout-animated move. It starts at the whole jump and closes in critically damped, so the bubble travels where the layout only jumps.

**Microbubble**: a small bubble that swells out of a moving window's film, rides its outline toward the trailing side, and then detaches, merges back or collapses.

**Wake**: the soap film a moving bubble leaves on the screen, with the microbubbles that detached into it. Like glass beads it stays at its screen position and drains, breaks up and disappears on its own.

**Vestige**: what a window animation leaves on the screen that then lives on its own, at its screen position, until it drains or evaporates: glass beads and the wake.
_Avoid_: residue, leftovers.

**Stall**: a gap between compositor frames longer than an animation can play through faithfully. Each animation decides its own response to a stall (abort, clamp, or restart), but what counts as a stall is defined once. Recovery is bounded: repeated or very long stalls end the animation cleanly, whatever its own response.

**Substep**: the fixed simulation time step shared by all liquid physics, so movement and transitions advance in lockstep.

**Tile**: the piece of a swarm window one agent carries. The tiles partition the window's capture box.

**Agent**: one member of a swarm: a steered point that carries a tile. **Docked** means resting on its place in the window and riding with it; **loose** means travelling.

**Creature**: what a loose agent is drawn as: its tile seen through a sprite sheet's silhouette. The simulation knows agents, never creatures.

**Workspace tail** (swarm): the outgoing workspace's loose agents still flying across the screen after the workspace's own slide has finished. They follow their window off-screen independently rather than stopping with the slide.

**Lock**: how far an agent's tile has merged into the window: 0 is a free creature, 1 the whole tile.

**Grip**: the window speed a docked agent holds on through; faster movement shakes it loose.

**Body**: the disc around a loose agent that other loose agents in transit cannot enter. Smaller than the creature drawn.

**Stagger**: the time over which a swarm's agents reach their places (opening) or let go (closing) one after another, in random order, rather than all at once.

**Rest direction**: the way an agent faces once settled; random per agent. Its tile is upright when it faces it.

**Blob**: the outline of the tiles merged so far: free corners rounded off, the notches between merged tiles filled in. It squares up into the window only when every tile is in.

**Smoke opening**: a rolling smoke head gathers and spreads into the window's outline. The window's details sharpen within that moving mass as it solidifies. Loose wisps keep drifting after the surface has formed.

**Smoke close**: the remaining solid content keeps its position while the smoke head forms. A close that interrupts movement blends out the existing deformation, not the forming head's shape. The head and its wake follow their own flow.

Cloth fold lighting has independent shading and shine controls; shine defaults to zero. Paper uses matte two-sided lighting and casts shadows between its folds. Its `shading` control does not change the material geometry or layer order.
