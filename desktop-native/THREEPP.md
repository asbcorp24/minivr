# Integrated ThreePP backend

The normal MiniVR Desktop Qt application now builds with ThreePP by default using the same pinned upstream revision as the standalone benchmark. It keeps the existing catalogue, tours, music, guides, cache, mouse controls and camera state.

The active backend is shown in diagnostics. ThreePP renders ordinary monoscopic 360 panoramas and prepared depth layers in the existing Qt OpenGL context. Presentation uses an on-GPU framebuffer blit; no CPU framebuffer readback.

The legacy backend remains necessary for high-resolution tile compositing, water/foliage animation, particles, fog, stars, day/night and lighting effects, stereo/180 projection, and ray-based depth rendering. These scenes automatically retain the old shader path instead of losing features. Prepared layers use their baked textures in ThreePP; matching the legacy high-resolution shared-photo shader is still pending. This is a staged migration, not full feature parity or verified performance.

Build using the existing desktop-native build procedure. Set MINIVR_LEGACY_GL=1 before launch for comparison, or configure CMake with -DMINIVR_WITH_THREEPP=OFF for a legacy-only build. Rebuild in Release and inspect the backend name and FPS in diagnostics. Windows compilation and embedded context rendering remain unverified; the standalone benchmark working does not prove Qt integration works.
