// SPDX-License-Identifier: GPL-3.0-or-later
// The Direct3D 9 side of the scene: the INTZ depth texture, the normal target, the three passes (normals, two debug
// views) and the swap of the client's depth-stencil surface for the readable one. It knows nothing of the extension's
// settings or the service; the runtime drives it.

#pragma once

#include "scene/Depth.hpp"
#include "scene/Targets.hpp"

#include <cstdint>
#include <string>

struct IDirect3DDevice9;
struct IDirect3DTexture9;
struct IDirect3DSurface9;
struct IDirect3DStateBlock9;
struct IDirect3DVertexDeclaration9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;

namespace scene
{
    /// What the device can do, and about whom the startup log line speaks.
    struct Capabilities
    {
        bool        intz = false;       ///< CheckDeviceFormat and CheckDepthStencilMatch accept the 'INTZ' depth texture
        bool        normalsHalf = false; ///< the normals are written to a 16-bit float target (else 8-bit)
        uint32_t    samples = 0;        ///< the colour target's multisample type
        uint32_t    width = 0, height = 0;
        std::string adapter;
        std::string detail; ///< why INTZ is refused, when it is
    };

    /// The part of the world the pass reads and writes, as fractions of the depth texture (v down).
    struct Window
    {
        float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
    };

    class SceneGpu final : public Gpu
    {
    public:
        ~SceneGpu() override;

        /// Asks the device what it can do and remembers it. False when there is no device to ask.
        bool Probe(IDirect3DDevice9* device, Capabilities& out);
        bool Probed() const { return m_probed; }
        IDirect3DDevice9* Device() const { return m_device; }

        // Gpu
        bool CreateDepth(uint32_t width, uint32_t height) override;
        bool CreateNormals(uint32_t width, uint32_t height) override;
        void ReleaseAll() override;

        /// The size and multisample type of the colour target now bound (0 when none).
        bool ColorTarget(uint32_t& width, uint32_t& height, uint32_t& samples) const;

        IDirect3DTexture9* DepthTexture() const { return m_depth; }
        IDirect3DTexture9* NormalTexture() const { return m_normals; }

        /// Makes the INTZ surface the device's depth-stencil surface and clears it; remembers the one it replaces. If
        /// `clientSlot` is the address of the engine's own pointer to the default depth surface and it holds the very
        /// surface being replaced, it is pointed at the INTZ one too for as long as it stays bound, so the engine's own
        /// returns to its default depth buffer after a render-to-texture pass land on it.
        bool BindDepth(void** clientSlot);
        /// Gives the device (and the engine's pointer) the surface they had. Idempotent.
        void UnbindDepth();
        bool DepthBound() const { return m_bound; }
        /// Whether the engine's pointer was found holding the replaced surface the last time (a proof of the offset).
        bool SlotPatched() const { return m_slotPatched; }
        /// Whether `surface` is the INTZ surface, or the client's surface saved while the INTZ one is bound.
        bool IsDepthSurface(const void* surface) const { return surface && surface == m_depthSurface; }
        bool IsSavedSurface(const void* surface) const { return surface && surface == m_savedDepth; }
        /// What of ours lives on the device now, for the log: "nothing" when nothing does.
        std::string Alive() const;

        /// Writes the view-space normals of the depth texture into the normal target.
        bool DrawNormals(const Projection& projection, const Window& window);

        /// Draws the depth (kind 0) or the normals (kind 1) over the whole colour target. `range` is the distance that the
        /// depth view shows as black.
        bool DrawDebug(int kind, const Projection& projection, float range);

        /// Releases what depends on the device but is not a resource of the targets (the state block, the programs).
        void ReleaseDeviceObjects();
        /// The device is about to be destroyed (everything of ours released first): forgets it, so nothing calls it
        /// again; the next device is probed afresh.
        void ForgetDevice();
        /// The device is gone already: drops every pointer of it without calling it (the engine's default-depth
        /// pointer is given its surface back, which needs no call).
        void AbandonDevice();

    private:
        bool MakePrograms();
        void ReleaseSaved();

        IDirect3DDevice9*            m_device = nullptr;
        bool                         m_probed = false;
        bool                         m_normalsHalf = false;
        IDirect3DTexture9*           m_depth = nullptr;
        IDirect3DSurface9*           m_depthSurface = nullptr;
        IDirect3DTexture9*           m_normals = nullptr;
        IDirect3DSurface9*           m_normalSurface = nullptr;
        IDirect3DSurface9*           m_savedDepth = nullptr;
        void**                       m_slot = nullptr;
        bool                         m_bound = false;
        bool                         m_slotPatched = false;
        IDirect3DStateBlock9*        m_block = nullptr;
        IDirect3DVertexDeclaration9* m_declaration = nullptr;
        IDirect3DVertexShader9*      m_vertex = nullptr;
        IDirect3DPixelShader9*       m_normalsShader = nullptr;
        IDirect3DPixelShader9*       m_debugDepth = nullptr;
        IDirect3DPixelShader9*       m_debugNormals = nullptr;
        bool                         m_programsFailed = false;
    };
}
