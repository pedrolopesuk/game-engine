# ADR 0004 — Thin Vulkan clear-frame backend

**Status:** implemented contract default. **Date:** 2026-10-04.
**Owner/approver:** project owner via Task 4 request; SDK installation separately approved.

## Context and decision

SDL window/input/timing are verified. The next smallest rendered capability is a real clear
render pass with correct WSI synchronization, resize/minimize handling and teardown.

Use pinned Vulkan-Headers 1.3.296, load functions via SDL's driver loader, and require Vulkan 1.1
graphics/presentation plus swapchain support. The public Renderer API accepts engine Window/Log
types only. Internal native access is a narrow friend bridge, not a gameplay-facing SDL/Vulkan API.
Own two fixed frame slots and image-specific presentation semaphores. Prefer a discrete compatible
GPU, SRGB B8 surface format and FIFO presentation; allow separate queue families through concurrent
sharing. Swapchain recreation is synchronous after device idle at this initial scale.

Khronos validation is optional at normal startup but explicitly reported. Enable synchronization
validation where supported. Strict acceptance checks fail rather than silently pass if either
validation capability is unavailable. `--no-render` is an explicit headless shell mode, never
an automatic fallback from a failed renderer. GPU tests are opt-in through `--gpu-tests`.

## Alternatives and consequences

SDL rendering would substitute the selected Vulkan architecture. A universal multi-backend
framework or new function-loader dependency would add complexity without a consumer. Requiring
the full SDK for every runtime build would impose tools that are unnecessary for a clear pass.
Shaders/graphics draw pipelines arrive with mesh rendering; an empty placeholder pipeline is
not counted as delivery.

The owner approved the official SDK installation to validate the actual GPU. It is development
tooling, not a shipped runtime dependency. This slice does not complete M1's 3D scene criteria.
