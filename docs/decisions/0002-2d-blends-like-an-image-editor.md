# 2D layers blend in display colours, 3D is lit in linear light

**Decision.** Sprites in 2D layers and the UI blend sRGB values directly, as image editors do. The 3D scene is lit
and blended in linear light in its own target, then placed behind the 2D layers.

**Why.** Pixel art and soft edges look exactly as drawn, down to the last value. Text keeps its weight: blending
text in linear light makes dark letters on a light ground too thin (measured, see `verified.md`). 3D lighting is
only right in linear light.

**Cost.** A half-transparent sprite looks slightly different in a 2D layer and in the 3D world.
