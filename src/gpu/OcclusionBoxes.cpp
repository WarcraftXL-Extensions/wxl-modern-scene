// SPDX-License-Identifier: GPL-3.0-or-later
// The boxes of the occlusion: the verification queries (the boxes drawn with colour writes off against the bound depth
// buffer) and the debug boxes (their edges as lines).

#include "gpu/OcclusionGpu.hpp"

#include "gpu/OcclusionPass.hpp"

#include <windows.h>
#include <d3d9.h>

namespace scene
{
    namespace
    {
        // The twelve triangles and the twelve edges of a box whose corner k is (k & 1 ? max : min, k & 2 ..., k & 4 ...).
        constexpr uint16_t kFaces[36] = { 0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                          2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3 };
        constexpr uint16_t kEdges[24] = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7 };

        /// The eye-relative world-to-clip matrix as four float rows (the program reads it row-major).
        void Rows(const occlusion::Mat4& worldToClip, const double eye[3], float out[16])
        {
            // clip = (p - eye + eye) * M: the translation row takes eye * M on top.
            const double* m = worldToClip.m;
            for (int c = 0; c < 4; ++c)
            {
                out[c]      = static_cast<float>(m[c]);
                out[4 + c]  = static_cast<float>(m[4 + c]);
                out[8 + c]  = static_cast<float>(m[8 + c]);
                out[12 + c] = static_cast<float>(eye[0] * m[c] + eye[1] * m[4 + c] + eye[2] * m[8 + c] + m[12 + c]);
            }
        }

        void Corners(const float mn[3], const float mx[3], const double eye[3], float out[24])
        {
            for (int k = 0; k < 8; ++k)
            {
                out[k * 3 + 0] = static_cast<float>(((k & 1) ? mx[0] : mn[0]) - eye[0]);
                out[k * 3 + 1] = static_cast<float>(((k & 2) ? mx[1] : mn[1]) - eye[1]);
                out[k * 3 + 2] = static_cast<float>(((k & 4) ? mx[2] : mn[2]) - eye[2]);
            }
        }
    }

    void OcclusionGpu::SetBoxState(const occlusion::Mat4& worldToClip, const double eye[3], bool queries)
    {
        SetCommonState(m_device);
        if (queries)
        {
            // Against the depth that is bound, nothing written.
            m_device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
            m_device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
            m_device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
        }
        else
        {
            m_device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
            m_device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
        }
        m_device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        float rows[16];
        Rows(worldToClip, eye, rows);
        m_device->SetVertexDeclaration(m_boxDeclaration);
        m_device->SetVertexShader(m_boxVertex);
        m_device->SetPixelShader(m_boxPixel);
        m_device->SetVertexShaderConstantF(0, rows, 4);
        const float white[4] = { 1, 1, 1, 1 };
        m_device->SetPixelShaderConstantF(0, white, 1);
        m_eye[0] = eye[0], m_eye[1] = eye[1], m_eye[2] = eye[2];
    }

    bool OcclusionGpu::OpenQueries(const occlusion::Mat4& worldToClip, const double eye[3])
    {
        if (!m_device || !m_supported || !MakePrograms()) return false;
        if (!MakeBlock()) return false;
        if (FAILED(m_block->Capture())) return false;
        SetBoxState(worldToClip, eye, true);
        m_queriesOpen = true;
        return true;
    }

    void OcclusionGpu::CloseQueries()
    {
        if (!m_queriesOpen) return;
        m_queriesOpen = false;
        m_block->Apply();
    }

    bool OcclusionGpu::Begin(uint32_t& handle)
    {
        if (!m_queriesOpen) return false;
        for (uint32_t k = 0; k < kQueries; ++k)
        {
            if (m_queryBusy[k]) continue;
            if (!m_queries[k] && (FAILED(m_device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &m_queries[k])) || !m_queries[k]))
            {
                m_queries[k] = nullptr;
                return false;
            }
            m_queries[k]->Issue(D3DISSUE_BEGIN);
            m_queryBusy[k] = true;
            handle         = k;
            return true;
        }
        return false;
    }

    void OcclusionGpu::Draw(const float boxMin[3], const float boxMax[3])
    {
        float corners[24];
        Corners(boxMin, boxMax, m_eye, corners);
        m_device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 8, 12, kFaces, D3DFMT_INDEX16, corners, sizeof(float) * 3);
    }

    void OcclusionGpu::End(uint32_t handle)
    {
        if (handle < kQueries && m_queries[handle]) m_queries[handle]->Issue(D3DISSUE_END);
    }

    int OcclusionGpu::Read(uint32_t handle, uint32_t& pixels)
    {
        if (handle >= kQueries || !m_queries[handle] || !m_queryBusy[handle]) return -1;
        DWORD visible = 0;
        const HRESULT hr = m_queries[handle]->GetData(&visible, sizeof visible, 0);
        if (hr == S_FALSE) return 0;
        m_queryBusy[handle] = false;
        if (FAILED(hr)) return -1;
        pixels = visible;
        return 1;
    }

    void OcclusionGpu::Drop(uint32_t handle)
    {
        if (handle < kQueries) m_queryBusy[handle] = false;
    }

    void OcclusionGpu::DrawBoxes(const std::vector<DebugBox>& boxes, const occlusion::Mat4& worldToClip, const double eye[3])
    {
        if (boxes.empty() || !m_device || !m_supported || !MakePrograms()) return;
        if (!MakeBlock()) return;
        if (FAILED(m_block->Capture())) return;
        SetBoxState(worldToClip, eye, false);
        for (const DebugBox& b : boxes)
        {
            const float colour[4] = { ((b.argb >> 16) & 0xFF) / 255.0f, ((b.argb >> 8) & 0xFF) / 255.0f, (b.argb & 0xFF) / 255.0f, 1.0f };
            m_device->SetPixelShaderConstantF(0, colour, 1);
            float corners[24];
            Corners(b.min, b.max, eye, corners);
            m_device->DrawIndexedPrimitiveUP(D3DPT_LINELIST, 0, 8, 12, kEdges, D3DFMT_INDEX16, corners, sizeof(float) * 3);
        }
        m_block->Apply();
    }
}
