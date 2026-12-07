# Lights

## Table of Contents
1. [Lightmaps](#Lightmaps)
2. [Fading](#Fading)
3. [Shadows](#Shadows)
4. [Reflections](#Reflections)

## Lightmaps
VPX renders lights using 'lightmaps', which basically renders a flat surface for the range that the light illuminates.
This surface may be either an opaque surface for 'Classic' lights, or a transparent additive surface for 'Halo' lights.

You may also choose to use custom lightmaps which are made of Flasher or Primitive objects, with their 'lightmap' property pointing to a light object.
Their opacity will then be modulated by the light intensity ratio.

## Fading
When a light is switched on or off, it fades up and down. VPX is able to simulate 3 behaviors:
- Incandescent bulb, for which a complete physical model is used, simulating the bulb's filament temperature (which can also be accessed from script) and tinting the light's color accordingly (no tint at full power, turning slightly red when cooling down),
- 'None' (shown as 'LED (None)' in the Windows editor), which switches instantaneously to the requested state (no fading),
- Linear, which performs a simple linear interpolation using the selected speed.

## Shadows
VPX only supports dynamic shadows between balls and lightmaps (from light objects or flasher/primitives used as the lightmap).
Shadows are enabled per light with 'Raytraced Ball Shadows'. For pre-10.8 tables, the 'Ball Shadows heuristic for pre-10.8 tables' setting (`Player.LegacyTableBallShadows`, default off) enables them on selected lights.
These shadows are computed using raytracing between the ball and the light source, as defined in the editor (using the defined surface offsetted by the given z property).

![Light position](img/Lights-Position.webp)

The softness of the shadow depends on the distance between ball and bulb, the radius of the ball, and the radius of the light emitting surface, set per light with 'Light Radius' (also used for the size of the light spot reflected on the balls). It defaults to 0.45 x the bulb mesh size for bulbs and to 10 VP units for other lights, and follows these settings until it is changed.

## Reflections
Light reflections on balls are directly rendered, if the corresponding checkbox is enabled in the editor.
Note that even a light set to 'None' mode for rendering (no lightmap) can have this checkbox enabled and therefore have its reflection visible on balls.

<sub><sup>[Information applicable to version 10.9.0 Beta]</sup></sub>
