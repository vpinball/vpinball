# Upgrading a table to 10.9.0

## Table of Contents
1. [Inputs](#inputs)
2. [VR/XR Setup](#vrxr-setup)
3. [Ball motion trail/blur](#ball-motion-trailblur)
4. [Light radius](#light-radius)
5. [Physics profile](#physics-profile)

VPX 10.9.0 tries to be entirely backwards compatible and should not require any update to existing tables. Informations below describe new features and how to support them.



## Inputs

As VPX used to be only available under Windows operating systems, its input system was tied to it, using a combination of Direct Input and native Windows methods, but also allowing to select XInput and SDL input for which support was added along the years.
This lead to some issues as these 3 input systems were not implemented in the same way, mixing joystick and gamepad definitions, allowing to select devices or accumulating them, and making the setup incompatible between them.
In VPX 10.9.0, the input system has been entirely rewritten to solve this issue, also integrating and allowing for new uses cases.

***As a consequence, input button/keys/joystick must be redefined when upgrading from an earlier release***



## VR/XR Setup

To support Virtual Reality and Mixed Reality play, tables must include environment elements like a room and a cabinet beside the usual playfield elements.

Each user setup is different, leading to different positioning of things in the real world. For example, a player may use a cabinet where the lockbar 
is placed at 80cm from the ground, while the simulated table has a cabinet with a lockbar placed at 85cm from ground. It is also unlikely that the player's
cabinet lockbar width will perfectly match the one of the emulated pinball cabinet.

VPX handles these differences by performing a few scaling and positioning which are applied depending on the category of each part. 
This is done by placing parts in part groups, and selecting a space reference in the part group properties (Inherit, Playfield or Room; Inherit uses the parent group's space, the root defaulting to Playfield):
- The **playfield** space corresponds to the playfield parts, including the cabinet which moves with it. It is placed at the playfield level, inclined according to the table inclination, and scaled to match user settings.
  The playfield level is defined as the user defined lockbar height (defined in the real world) minus the distance between the glass and the playfield (bottom glass height).
  The scale is defined by the relative difference between the user defined lockbar width and the emulated table lockbar width, computed from the playfield width.
- The **room** space corresponds to the room parts. These parts are rendered as is, using headset roomscale acquisition, without any transformation.

To sum it up:
- the cabinet, playfield and feets are ***scaled*** according to the user defined ***lockbar width*** against the table's lockbar width, computed from the playfield width,
- the cabinet, playfield and feets are ***positioned*** so that the cabinet 3D model's ***lockbar height*** matches the real world user defined lockbar height,
- the playfield and the cabinet it carries are inclined by the inclination defined by the table author,
- the room is kept untransformed and displayed at real world scale.

An example is provided in the default table which contains the setup and elements for a standard WPC sized cabinet.

![Space References](img/Space-references.svg)



## Ball motion trail/blur

VPX used to only provide fake/hacked ball motion trails. These are now deprecated in favor of a cleaner motion blur. There is nothing to do on the table authoring side as these parameters have moved to the general application settings.

## Light radius

Lights have a new 'Light Radius' property: the radius of the light emitting surface, which defines both the size of the light spot reflected on the balls and the softness of the raytraced ball shadows. Tables saved before it existed get the value the ball reflections used (0.45 x the bulb mesh size for bulbs, 10 VP units for other lights), so their reflections are unchanged. Their raytraced ball shadows used a fixed radius of 5 VP units instead: they now use the light radius too, so they change: softer for inserts (twice the previous radius) and for bulbs larger than about 11 units, sharper for smaller bulbs. Setting the radius of a light to 5 gives its previous shadows back, with a different reflected spot size.



## Physics profile

The physics engine behavior is selected per table: table Physics page > Physics Profile.
- **10.8**: reproduces the VPX 10.8 physics, including its bugs. Tables saved before 10.9 load with it, so they keep playing as they were tuned.
- **10.9**: the corrected physics engine. New tables use it.

Nothing needs to be done to keep an existing table as it is. Moving it to 10.9 makes it more physically accurate, but changes some behaviors it may have been tuned for. This section lists them and how to compensate.

### What the 10.9 profile changes

Contacts (balls resting, rolling or sliding on/against walls, rubbers, ramps, the playfield, the glass, flippers, other balls):
- slow shallow touches of walls and rigid polygons were dropped (bogus hit time): no contact until the ball penetrated
- the contact friction was bounded by the gravity component alone: almost no friction on walls, none on the top glass. A ball pressed against a wall (orbits, curved ramp walls, wire ramp side wires, guide rails) now gets the friction of the wall
- the sliding friction depended on the physics step length: skidding balls now start rolling sooner
- sliding balls on walls got static instead of dynamic friction (the static-friction test checked the surface orientation)
- a ball resting against a contact could climb up its support and jitter
- a slow ball embedded deeper than the touch layer in the playfield was ignored and could sink through
- the ball mass was handled wrongly: balls with a non-default mass rested and rolled differently (no change for mass 1)
- the resting ball spin damping heuristic is disabled: friction bleeds the spin of resting balls. A spinning ball can roll off posts or scoop edges where 10.8 stopped it

Flippers:
- the moment of inertia uses the real flipper shape instead of a rod: the swing speed and the ball response change (see below)
- a ball rolling on a flipper got only about a tenth of the flipper friction: cradles, post passes, live and drop catches grip more
- a spinning ball could lose its support on a flipper, and a ball on a swinging flipper got too little support (it lagged, then bounced off): it is now carried
- a ball resting on a flipper held on its stop got only part of the support
- Flipper.Mass set by the script was reverted to the editor value when the flipper physics were updated (e.g. OverridePhysics)

Collisions:
- wall collision friction was bounded by the impulse before the bounce only: it is now bounded by the whole bounce impulse (1 + elasticity times the 10.8 bound), as for flipper collisions. Shallow hits on elastic, grippy parts lose more speed (see below)
- a fast ball already slightly inside a wall corner or a ramp/primitive edge was not hit by it
- very thin collidable triangles (imprecise normal) are dropped
- ramp side walls are the exact sloped quads: no more dead zones on steep sections, no phantom hits below raised parts
- ball vs ball collisions: restitution 0.9 instead of 0.8 (hardened steel), friction (spin exchange), the overlap correction uses the current overlap split by mass (a ball locked in a kicker is not moved), stacked balls no longer jitter with a high table gravity

Gates and spinners:
- the gate wire/plate is modeled: the ball is only stopped where the wire/plate cannot follow (closed side of a one-way gate, or pushed against its angle limit). The closed side of a one-way gate only blocks while the wire/plate rests on its stop
- a wire/plate pushed against its angle limit let the ball pass through it: the ball is now stopped there (see below)
- the bracket side plates of visible gates collide, instead of a thin post at each axis end. They reach 5% of the gate length below the axle: with the axle at about the ball height (default Height 50 before 10.9), a ball passing near an end of the gate catches a plate. Invisible gates have no bracket collider
- edges and contact zones use the actual ball size (were sized for the default ball), and the actual wire/plate height: balls pass below a high mounted gate or spinner
- Gate.TwoWay set by the script also opens/closes the closed side of a one-way gate (10.8: only the Hit event side). Gate.Collidable and Gate.Move apply to it

Triggers and kickers:
- trigger and kicker Hit/Unhit events moved the ball forward by a bit: scripts relying on trigger timing may need a check
- non-legacy kickers on raised surfaces practically never captured a slow ball (the capture height was scaled with the surface height): they now do

### The conversion wizard

Changing the profile from 10.8 to 10.9 in the editors (Win32 and Live) opens a step by step wizard. Nothing is changed before 'Apply', and the conversion is a single undo step. Cancel keeps the 10.8 profile. Not available while inspecting a running table in the Live editor.
1. Introduction
2. Flippers: choose how to convert them (see below), with the planned change per flipper
3. Rubbers: optionally restore the 10.8 collision friction of elastic rubbers (see below)
4. Gates: raise the gates whose bracket plates reach into the ball (default, see below)
5. Manual Checks: the parts and script lines found to behave differently (gates, spinners, kickers, flippers using a global physics set, script writes to Flipper.Mass/Strength, Gate.TwoWay, Kicker.HitAccuracy, nFozzy/Roth and JP physics routines). Parts outside of the playfield space (e.g. VR room) are ignored. In the Live editor, picking an item selects its part or script line
6. Review: the planned changes, and Apply

After Apply, a last page lists what to re-test, with a report to copy.

Changing the profile back from 10.9 to 10.8 shows a warning: elements tuned with 10.9 need re-tweaking (flipper Mass/Strength converted by the wizard, friction, gates (raised by the wizard) and spinners, kickers on raised surfaces, ball vs ball collisions, script code relying on the 10.9 behavior).

### Flippers

10.8 models the flipper as a rod. With k the ratio of the shape inertia to the rod inertia:

| Flipper (base radius / end radius / length) | k |
|---|---|
| 20.6 / 11.8 / 114.6 (new default, a 3" bat: 147 VPU to the tip) | 0.88 |
| 21.5 / 13 / 130 (former default) | 0.90 |
| 20.6 / 11.8 / 117.7 | 0.88 |
| 25 / 13 / 130 | 0.84 |
| 15 / 6 / 130 (thin) | 0.75 |
| 20 / 20 / 130 (as wide at the end as at the base) | 1.16 |

The wizard offers:
- **Keep the 10.8 flipper** (default): Mass / k. The moment of inertia is the 10.8 one, so the swing and the ball response stay identical to 10.8. Only the flipper contact fixes apply. Flipper.Mass written by the script must be divided by k too, Flipper.Strength values stay valid
- **Keep the 10.8 swing only**: Strength * k. The swing (speed, coil ramp-up, end-of-stroke, return) stays identical to 10.8, the ball response uses the real shape: tapered flippers give the ball less speed (default flipper: up to about 7% at the tip). Flipper.Strength written by the script must be multiplied by k too
- **Use the 10.9 flipper as is**: tapered flippers swing faster (default flipper: about 5% shorter swing time). The flipper tuning, including script physics routines, needs re-tuning

Flippers using a global physics set (Override Physics) are not converted: their values are stored in the application settings, not in the table.

New flippers and rubbers get new defaults (existing tables keep their values): a 3" flipper (147 VPU to the tip) with Mass 1.14, Elasticity 0.88,
Elasticity Falloff 0.15, Friction 0.9 and Return 0.055, rubbers with Elasticity 0.9, Elasticity Falloff 0.17 and Friction 0.9. They follow the VPW (nFozzy)
settings (JP's physics settings agree on the flipper size, mass and friction); their flipper Mass 1, tuned on 10.8, is 1.14 on 10.9 (Mass / k). See docs/PhysicValues.txt for the
recommended values. The Scatter Angle of a flipper is not used by the physics.

### Rubbers and walls

Speed a rolling ball keeps along an elastic rubber (elasticity 0.8, falloff 0.4, friction 0.6) after a hit, once it rolls again:

| Hit angle | 10.8 | 10.9 | 10.9, friction / (1 + elasticity) |
|---|---|---|---|
| 5° | 0.96 | 0.93 | 0.96 |
| 10° | 0.91 | 0.86 | 0.91 |
| 20° | 0.80 | 0.75 | 0.80 |
| 30° and more | same | same | same |

Dividing the friction by (1 + elasticity) gives the 10.8 collision friction back (exact without elasticity falloff), but also lowers the friction of balls resting or rolling against the part. The 10.9 bound is the physically correct one. The wizard option applies it to the collidable rubbers with an elasticity of at least 0.5 (parts using a physics material get their own copy of its values). Walls, ramps and primitives are not changed by the wizard, as their material also drives the rolling and sliding on their tops and floors.

An unusually high friction (e.g. 0.9 on rubber posts) makes the difference larger: lowering it to the value of the other rubbers is a simple alternative.

### Gates and spinners

- one-way gates: the closed side only blocks while the wire/plate rests on its stop
- angle limits: a limit of 90 degrees or more lets the ball pass (the wire/plate lies flat over it). A lower limit that leaves the end of the wire/plate below the top of the ball stops the ball: it wedges under it or rebounds only slightly, with the gate's own Elasticity/Friction/Scatter (not used there by 10.8). Raise the limit if balls must pass
- brackets: the side plates of visible gates reach into the ball when the axle is lower than ball diameter + 5% of the gate length (e.g. a ball running along an orbit wall past the end of a gate at Height 50 loses about a third of its speed). The wizard raises such gates so that the plates clear the ball by 1 VPU (Height 50 to 56 for a length of 100), also invisible gates and gates without a shown bracket (their plates would collide once shown); the wire/plate still hangs into the ball's path. This matches real gates: the axle must be above the ball so that it passes below the swung wire (ball + wire radius, about 28 mm = 52 VPU), so the former default Height 50 was too low: new gates now default to 56. On 10.9 tables, the Audit & Fix window flags visible gates whose plates reach into the ball and offers to raise them. The VPX gate proportions (wire width and depth, plate spacing) match a real Bally/Williams one-way gate. Not modeled: the lower part of a real bracket, down to its mounting feet outside the lane, so a ball in a lane wider than the gate passes below the raised plates. Re-check lanes where balls pass beside a gate's wire, and invisible gates with 'Show Bracket' (no bracket collider anymore: add a wall or post if a lane relied on the 10.8 posts)
- high mounted gates and spinners: balls now pass below them. Lower them if balls must hit them
- re-check the damping and elasticity tuning

### Kickers

Non-legacy kickers on raised surfaces now capture slow balls below surface height + ball radius * Hit Accuracy (10.8: (surface height + ball radius) * Hit Accuracy). Re-check their Hit Accuracy, and remove script workarounds for missed captures (timers, helper triggers).

### What to re-test

No setting restores these 10.8 behaviors:
- ramps and orbits that balls barely made (wall contact friction): lower the friction of that wall or ramp if needed
- cradles, post passes, live catches and drop catches (flipper contact friction and support)
- captive balls, Newton balls, ball locks and troughs (ball vs ball collisions)
- balls coming to rest on posts or scoop edges (no spin damping heuristic)
- steep ramp sections, and balls rolling below raised ramps (exact ramp side walls)
- lanes passing beside or near the ends of gates not raised by the wizard (bracket side plates)
- script logic depending on trigger timing
- script code compensating for a non-default ball mass



<sub><sup>[Information applicable to version 10.9.0]</sup></sub>
