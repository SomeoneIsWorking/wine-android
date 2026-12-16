---
id: "0007"
title: "DXVK's HUD draws nothing on the Maleoon 910"
status: resolved
created: 2026-12-16
---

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

Likely cause, from reading the code: in v3.2.1 `DxvkSwapchainBlitter::createHudImage` left the
HUD image's sampled view commented out, so on the composition path (`needsComposition`: a UNORM
swap image in the sRGB colour space) the HUD is drawn into its image and never composited.
Upstream master `882df465` creates the view; the fork carries it since its rebase on master
(2026-12-16). Not proven on the tablet: that the Maleoon's swap chain takes the composition path
and that the HUD now shows need the screen.

Fixed (2026-12-16): with the fork on master, `dxvk.hud = fps,devinfo` in Snakebird's `dxvk.conf`
draws the HUD on the tablet over the game's menu (device name, driver, `FPS: 46.1`;
`scratch/snakebird/hud-111549`). Hades' log on the tablet shows its swap chain as
`VK_FORMAT_R8G8B8A8_UNORM` in `VK_COLOR_SPACE_SRGB_NONLINEAR_KHR`, the composition path the
upstream fix covers.
