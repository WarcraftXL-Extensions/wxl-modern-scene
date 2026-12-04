// SPDX-License-Identifier: GPL-3.0-or-later
// Occlusion from an earlier frame's depth, with no client and no device: the camera of a frame, the snapshot of the
// occluders' depth (the near and far depth of each block of pixels, as the GPU pass writes it), its reprojection into
// the current camera, and the test of a world box against it.
//
// The rule it holds to: a box is called hidden only when every texel its screen rectangle covers holds an occluder
// known to lie in front of the box's nearest point. What is not known is not hidden:
// - a block that is not one smooth surface (an edge or a step in it, a gap, the sky) is no occluder, nor are the blocks
//   beside a jump between blocks;
// - where the camera moved, the surfaces seen before are moved to where they are now (each block as a point at its far
//   depth, pushed back by its spread); a texel no block lands on (what the movement uncovered) is no occluder, nor is a
//   block whose spread, seen from where the camera is now, could put it more than half a texel off;
// - a texel occludes only when its eight neighbours were landed on too, at the farthest depth of the nine (half a texel
//   of misplacement, the size of a block, cannot uncover anything);
// - a box crossing the near plane, an unknown camera or a camera that jumped is never hidden.

#pragma once

#include <cstdint>
#include <vector>

namespace scene::occlusion
{
    /// A row-major 4x4 matrix in Direct3D's convention: a point is a row vector, p' = p * M.
    struct Mat4
    {
        double m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

        static Mat4 From(const float values[16]);
        Mat4        operator*(const Mat4& other) const;
        /// False when the matrix cannot be inverted.
        bool Inverse(Mat4& out) const;
    };

    /// How a frame looked at the world: the matrices it was drawn with and what follows from them.
    struct Camera
    {
        Mat4  worldToView;
        Mat4  viewToWorld;
        Mat4  projection;
        Mat4  worldToClip;
        double eye[3] = { 0, 0, 0 }; ///< the camera's position in the world
        float nearZ = 0.0f;          ///< where the projection's near plane lies, in yards along the view axis
        bool  valid = false;
    };

    /// The camera of `worldToView` (the world, as the caller draws it, into D3D view space: x right, y up, z into the
    /// screen) and `projection` (a D3D perspective projection, depth 0..1, w = view z, no skew). False for anything else:
    /// an orthographic or skewed projection, a view that cannot be inverted, a value that is not finite.
    bool MakeCamera(const float worldToView[16], const float projection[16], Camera& out);

    /// The occluders' depth at one moment: a grid over the viewport, each texel the near and far view depth (yards) of
    /// the `block` x `block` pixels it stands for. A far depth at or past kSky is the sky, or nothing drawn; a near depth
    /// at or below 0 a block that is not one smooth surface (BlockOf).
    struct Snapshot
    {
        uint32_t           width = 0, height = 0;       ///< texels
        uint32_t           pixelsX = 0, pixelsY = 0;    ///< the viewport, in pixels
        uint32_t           block = 8;                   ///< pixels per texel side
        /// Where the sample of a pixel lies in it, in pixels from its left (top) edge: 0.5 by the rule of Direct3D 10 and
        /// later, 0 by Direct3D 9's, whose samples sit at whole screen positions (the client's).
        float              pixelCentre = 0.5f;
        std::vector<float> nearZ, farZ;                 ///< width * height, row 0 at the top
        Camera             camera;
        uint32_t           frame = 0;                   ///< the world pass it was taken in
        bool               valid = false;
    };

    constexpr float kSky = 1.0e29f;

    /// How far a block's depths may stray from one smooth surface: this many yards plus this share of the depth.
    constexpr float kPlaneAbsolute = 0.25f;
    constexpr float kPlaneRelative = 0.02f;

    /// What the GPU pass writes for a block of view depths (`z`, `n` x `n`, row-major, kSky for the sky): its near and far
    /// depth, the near one negated when the block is not one smooth surface. A plane's 1/z is affine across the screen,
    /// so the block is one surface when every depth lies within kPlaneAbsolute + kPlaneRelative * z of the surface that
    /// its four corners span in 1/z. programs/Occlusion.hlsl is a port of this function.
    void BlockOf(const float* z, uint32_t n, float& nearZ, float& farZ);

    /// The centre of texel (i, j) in normalised device coordinates (the last row and column may stand for fewer pixels).
    void TexelCentre(const Snapshot& snapshot, uint32_t i, uint32_t j, double& ndcX, double& ndcY);

    /// Marks as no occluder every texel the box's screen rectangle (as the snapshot's camera saw it) touches, and the
    /// ring around it: a moving object drawn among the occluders (a transport) must not occlude where it was.
    void Exclude(Snapshot& snapshot, const float boxMin[3], const float boxMax[3]);

    struct Params
    {
        float jumpAbsolute = 0.5f;   ///< two neighbouring blocks are one surface when the gap between their depths is at
        float jumpRelative = 0.03f;  ///< most this (yards) plus this share of the depth
        float slack        = 0.05f;  ///< yards added behind every occluder, and kept between it and a box
        float maxJump      = 40.0f;  ///< a camera that moved farther than this (yards) since the snapshot: nothing is known
        uint32_t maxAge    = 8;      ///< world passes after which a snapshot is too old to use
    };

    /// The occlusion of the current frame: the snapshot's occluders moved into the current camera, on the snapshot's grid
    /// (`block` pixels a texel, over a viewport of the snapshot's size), and a pyramid of their farthest depths.
    class Buffer
    {
    public:
        /// Builds the buffer for `now` from `snapshot`. False (and nothing hidden until the next build) when the snapshot
        /// is missing, too old for `frame`, from a camera that jumped, or when `now` is not usable.
        bool Build(const Snapshot& snapshot, const Camera& now, uint32_t frame, const Params& params = {});
        void Clear();

        bool Valid() const { return m_valid; }
        const Camera& CameraNow() const { return m_camera; }
        uint32_t Width() const { return m_width; }
        uint32_t Height() const { return m_height; }
        /// Texels of the finest level that occlude something.
        uint32_t Occluding() const { return m_occluding; }
        /// The farthest occluder depth of texel (x, y) of `level` (kSky: no occluder).
        float At(uint32_t level, uint32_t x, uint32_t y) const;
        uint32_t Levels() const { return static_cast<uint32_t>(m_levels.size()); }

        enum class Result : uint8_t
        {
            Unknown,  ///< no buffer this frame
            Near,     ///< the box reaches the near plane, or the camera is in it
            Outside,  ///< the box is off the screen (the client's frustum test owns that case)
            Visible,  ///< some texel it covers holds no occluder in front of it
            Hidden,   ///< every texel it covers holds an occluder in front of its nearest point
        };
        Result TestBox(const float boxMin[3], const float boxMax[3]) const;

    private:
        struct Level
        {
            uint32_t width = 0, height = 0;
            std::vector<float> depth;
        };

        Camera             m_camera;
        Params             m_params;
        uint32_t           m_width = 0, m_height = 0, m_occluding = 0;
        uint32_t           m_pixelsX = 0, m_pixelsY = 0, m_block = 1;
        std::vector<Level> m_levels;
        struct Term_
        {
            float a, b, x, y, w;
        };
        std::vector<Term_> m_columns, m_rows;
        std::vector<float> m_landed, m_rowMax;
        std::vector<uint32_t> m_count;
        bool               m_valid = false;
    };
}
