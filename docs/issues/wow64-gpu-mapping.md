# WoW64 GPU mapping

A 32-bit game's Direct3D cannot reach GPU memory on the MatePad: the first buffer upload crashes in
wined3d (`adapter_vk_copy_bo_address` copying into NULL).

- Seen with Snakebird (Unity 4.6, D3D9 on wined3d's Vulkan renderer) after "Input initialized".
- Cause: `vkMapMemory` returns an address above 4 GB, which a WoW64 process cannot use, and
  `win32u_vkMapMemory2KHR` refuses it. The `hvgr` driver offers neither `VK_EXT_map_memory_placed`
  nor `VK_EXT_external_memory_host`, the two ways Wine places a mapping low.
- Ruled out: moving the driver's mapping (`/dev/hvgr0`, shared, one page past the allocation) with
  `mremap` fails with `EINVAL`, and mapping the same fd and offset again fails with `EINVAL`.
- Remaining route: a low shadow of each mapping, kept in step with the driver's mapping through write
  watches at submit and after waits. Large, and it costs a copy per submit.
- 64-bit games are not affected.
