# DXVK's HUD draws nothing on the Maleoon 910

On 2026-12-15 `DXVK_HUD=fps` showed nothing on the tablet (BKY-W09) in Snakebird (D3D9) or Hades
(D3D11) through the fork, while both games drew. That run predates the 2026-12-16 fork changes to
the presenter (zeroed views for an absent HUD or cursor, present semaphores per swap image) and to
shader names, so the defect is not confirmed on HEAD; it needs the tablet's screen, which waits on
the cover sensor.

The HUD's text pass (`hud/dxvk_hud_renderer.cpp`) draws all its strings with one
`vkCmdDrawIndirect` of several draws, picks each string by `gl_DrawID`, and its GLSL stages carry
names that differ between the vertex outputs and the fragment inputs. Ruled out on the tablet on
2026-12-16 with `tests/vk-interface` (plain Vulkan, no screen, every check passes on the Maleoon
and on RADV under the validation layer):

- fragment inputs named apart from the vertex outputs, named alike, and with no names;
- `gl_DrawID` across a two-draw indirect call, with and without names.

On the PC the bench under Wine with `DXVK_HUD=full`, the Maleoon-like mask
(`dxvk.bufferOffsetAlignment = 256`, descriptor heap, descriptor buffer and BC hidden) and the
validation layer logs no message (2026-12-16).

Next: a tablet screenshot of Hades or the bench with `DXVK_HUD=fps` on HEAD.
