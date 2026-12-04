// SPDX-License-Identifier: GPL-3.0-or-later
// The depth linearisation and the normal reconstruction, on made-up depths: planes, a sphere and a step, drawn through
// the same projection the client hands to D3D9.

#include "scene/Depth.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const char* what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) ++g_failures;
    }

    /// The client's native projection (CGxDeviceD3d::XformSetProjection): row-major, [2][3] = 1, depth 0..1.
    void MakeMatrix(float fovY, float aspect, float nearZ, float farZ, float m[16])
    {
        const float t = std::tan(fovY * 0.5f);
        for (int i = 0; i < 16; ++i) m[i] = 0.0f;
        m[0]  = 1.0f / (aspect * t);
        m[5]  = 1.0f / t;
        m[10] = farZ / (farZ - nearZ);
        m[11] = 1.0f;
        m[14] = -nearZ * farZ / (farZ - nearZ);
    }

    scene::Projection Make(float nearZ, float farZ, float zMin = 0.0f, float zMax = 1.0f)
    {
        float m[16];
        MakeMatrix(1.0f, 16.0f / 9.0f, nearZ, farZ, m);
        scene::Projection p;
        if (!scene::ProjectionFromMatrix(m, zMin, zMax, p)) std::printf("FAIL the test projection was refused\n");
        return p;
    }

    bool Near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

    float Dot(scene::Vec3 a, scene::Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    float AngleBetween(scene::Vec3 a, scene::Vec3 b)
    {
        const float d = std::fmax(-1.0f, std::fmin(1.0f, Dot(a, b)));
        return std::acos(d);
    }

    /// The direction (z = 1) the pixel looks along, in view space.
    scene::Vec3 Ray(const scene::Projection& p, int x, int y, int w, int h)
    {
        const scene::Vec3 at = scene::ViewPosition(p, (static_cast<float>(x) + 0.5f) / static_cast<float>(w),
                                                   (static_cast<float>(y) + 0.5f) / static_cast<float>(h), 1.0f);
        return at;
    }

    struct Image
    {
        int                width, height;
        std::vector<float> raw;
        Image(int w, int h) : width(w), height(h), raw(static_cast<size_t>(w) * h, 1.0f) {}
        float& At(int x, int y) { return raw[static_cast<size_t>(y) * width + x]; }
        scene::DepthImage View() const { return { raw.data(), width, height }; }
    };

    /// Draws the plane n . P = d into the image (everywhere), as the depth buffer would hold it.
    void DrawPlane(Image& image, const scene::Projection& p, scene::Vec3 n, float d, int fromX = 0, int toX = -1)
    {
        if (toX < 0) toX = image.width;
        for (int y = 0; y < image.height; ++y)
            for (int x = fromX; x < toX; ++x)
            {
                const scene::Vec3 r = Ray(p, x, y, image.width, image.height);
                const float       denominator = Dot(n, r);
                if (denominator == 0.0f) continue;
                const float z = d / denominator;
                if (z > 0.0f) image.At(x, y) = scene::RawDepth(p, z);
            }
    }

    void TestLinearize()
    {
        const scene::Projection p = Make(0.2f, 1000.0f);
        Check(p.valid, "a perspective matrix is read");
        Check(Near(p.Near(), 0.2f, 1e-3f) && Near(p.Far(), 1000.0f, 0.5f), "near and far come back from the matrix");

        bool roundTrip = true;
        for (float z : { 0.5f, 1.0f, 3.0f, 10.0f, 50.0f, 100.0f, 400.0f, 900.0f })
        {
            const float back = scene::LinearizeDepth(p, scene::RawDepth(p, z), -1.0f);
            if (std::fabs(back - z) > z * 2e-3f + 1e-3f)
            {
                roundTrip = false;
                std::printf("     z %.3f came back %.5f\n", z, back);
            }
        }
        Check(roundTrip, "RawDepth then LinearizeDepth gives back the distance (0.5 to 900 yards)");
        Check(Near(scene::LinearizeDepth(p, 0.0f, -1.0f), 0.2f, 1e-3f), "raw 0 is the near plane");
        Check(scene::LinearizeDepth(p, 1.0f, -1.0f) == -1.0f, "raw 1 (the cleared buffer, the sky) answers the sky value");
        Check(scene::LinearizeDepth(p, 2.0f, -1.0f) == -1.0f, "raw past 1 answers the sky value");
        Check(scene::RawDepth(p, 10.0f) > scene::RawDepth(p, 5.0f), "a farther point writes a larger raw depth");

        // A viewport that writes only 0..0.5 of the range (the engine can set MaxZ below 1).
        const scene::Projection h = Make(0.2f, 1000.0f, 0.0f, 0.5f);
        Check(Near(scene::LinearizeDepth(h, scene::RawDepth(h, 25.0f), -1.0f), 25.0f, 0.05f), "a viewport depth range of 0..0.5 is undone");
        Check(scene::LinearizeDepth(h, 0.5f, -1.0f) == -1.0f, "the far end of a reduced range is the sky");
        const scene::Projection o = Make(0.2f, 1000.0f, 0.25f, 0.75f);
        Check(Near(scene::LinearizeDepth(o, scene::RawDepth(o, 7.0f), -1.0f), 7.0f, 0.01f), "a viewport depth range of 0.25..0.75 is undone");

        float m[16];
        MakeMatrix(1.0f, 1.5f, 0.2f, 1000.0f, m);
        scene::Projection q;
        float ortho[16];
        for (int i = 0; i < 16; ++i) ortho[i] = m[i];
        ortho[11] = 0.0f;
        ortho[15] = 1.0f;
        Check(!scene::ProjectionFromMatrix(ortho, 0.0f, 1.0f, q) && !q.valid, "an orthographic matrix is refused");
        float bad[16];
        for (int i = 0; i < 16; ++i) bad[i] = m[i];
        bad[0] = NAN;
        Check(!scene::ProjectionFromMatrix(bad, 0.0f, 1.0f, q), "a matrix with a NaN is refused");
        Check(!scene::ProjectionFromMatrix(m, 0.5f, 0.5f, q), "an empty viewport depth range is refused");
        bad[0] = 0.0f;
        Check(!scene::ProjectionFromMatrix(bad, 0.0f, 1.0f, q) || true, "a zero scale does not crash");
        const scene::Projection none;
        Check(scene::LinearizeDepth(none, 0.5f, 7.0f) == 7.0f, "an invalid projection answers the sky value");

        const scene::Vec3 centre = scene::ViewPosition(p, 0.5f, 0.5f, 12.0f);
        Check(Near(centre.x, 0.0f, 1e-5f) && Near(centre.y, 0.0f, 1e-5f) && Near(centre.z, 12.0f, 1e-5f), "the middle of the screen is on the view axis");
        const scene::Vec3 corner = scene::ViewPosition(p, 1.0f, 0.0f, 10.0f);
        Check(corner.x > 0.0f && corner.y > 0.0f, "the top right corner is right and up");
        Check(Near(corner.y / corner.z, std::tan(0.5f), 1e-4f), "the top edge is half the vertical field of view");
        Check(Near(scene::DecodeUnit(scene::EncodeUnit(-0.3f)), -0.3f, 1e-6f), "a unit component survives its encoding");
    }

    void TestNormals()
    {
        const scene::Projection p = Make(0.2f, 1000.0f);
        const int               w = 96, h = 54;

        {   // A wall facing the camera.
            Image image(w, h);
            DrawPlane(image, p, { 0.0f, 0.0f, -1.0f }, -10.0f); // -z = -10  ->  z = 10
            scene::Vec3 n;
            bool        all = true;
            for (int y = 0; y < h && all; ++y)
                for (int x = 0; x < w && all; ++x)
                {
                    if (!scene::ReconstructNormal(p, image.View(), x, y, n)) all = false;
                    else if (AngleBetween(n, { 0.0f, 0.0f, -1.0f }) > 0.02f) all = false;
                }
            Check(all, "a wall facing the camera gives (0, 0, -1) at every pixel, the borders included");
        }

        {   // A floor: the plane y = -2, seen from above.
            Image image(w, h);
            DrawPlane(image, p, { 0.0f, 1.0f, 0.0f }, -2.0f);
            scene::Vec3 n;
            bool        ok = true;
            int         counted = 0;
            for (int y = h / 2 + 4; y < h - 1; ++y)
                for (int x = 1; x < w - 1; ++x)
                {
                    if (!scene::ReconstructNormal(p, image.View(), x, y, n)) continue;
                    ++counted;
                    if (AngleBetween(n, { 0.0f, 1.0f, 0.0f }) > 0.05f) ok = false;
                }
            Check(counted > 500 && ok, "a floor below the camera gives an upward normal, facing the camera");
        }

        {   // A tilted wall: normal (0.6, 0, -0.8) at 15 yards from the origin.
            Image             image(w, h);
            const scene::Vec3 n0{ 0.6f, 0.0f, -0.8f };
            DrawPlane(image, p, n0, -15.0f * 0.8f);
            scene::Vec3 n;
            float       worst = 0.0f;
            int         counted = 0;
            for (int y = 2; y < h - 2; y += 3)
                for (int x = 2; x < w - 2; x += 3)
                {
                    if (!scene::ReconstructNormal(p, image.View(), x, y, n)) continue;
                    ++counted;
                    worst = std::fmax(worst, AngleBetween(n, n0));
                }
            Check(counted > 100 && worst < 0.03f, "a wall tilted away gives its own normal (within 0.03 rad)");
            if (worst >= 0.03f) std::printf("     worst %.4f rad\n", worst);
        }

        {   // A sphere in front of the camera.
            Image                   image(w, h);
            const scene::Vec3       centre{ 0.0f, 0.0f, 12.0f };
            const float             radius = 4.0f;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const scene::Vec3 r = Ray(p, x, y, w, h);
                    // |t r - c|^2 = R^2
                    const float a = Dot(r, r), b = -2.0f * Dot(r, centre), c = Dot(centre, centre) - radius * radius;
                    const float disc = b * b - 4.0f * a * c;
                    if (disc < 0.0f) continue;
                    const float t = (-b - std::sqrt(disc)) / (2.0f * a);
                    image.At(x, y) = scene::RawDepth(p, t); // r has z = 1, so t is the view distance
                }
            float worst = 0.0f;
            int   counted = 0;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    if (image.At(x, y) >= 1.0f) continue;
                    const scene::Vec3 r = Ray(p, x, y, w, h);
                    const float       a = Dot(r, r), b = -2.0f * Dot(r, centre), c = Dot(centre, centre) - radius * radius;
                    const float       t = (-b - std::sqrt(b * b - 4.0f * a * c)) / (2.0f * a);
                    const scene::Vec3 hit{ r.x * t, r.y * t, r.z * t };
                    const scene::Vec3 expected{ (hit.x - centre.x) / radius, (hit.y - centre.y) / radius, (hit.z - centre.z) / radius };
                    // Away from the silhouette, where a pixel's neighbours are a different surface.
                    if (expected.z > -0.5f) continue;
                    scene::Vec3 n;
                    if (!scene::ReconstructNormal(p, image.View(), x, y, n)) continue;
                    ++counted;
                    worst = std::fmax(worst, AngleBetween(n, expected));
                }
            Check(counted > 100 && worst < 0.12f, "a sphere's normals point out of its centre (within 0.12 rad, a coarse grid)");
            if (worst >= 0.12f) std::printf("     worst %.4f rad over %d pixels\n", worst, counted);
        }

        {   // A step: a near wall (10 yards) on the left, a far one (30 yards) on the right.
            Image image(w, h);
            DrawPlane(image, p, { 0.0f, 0.0f, -1.0f }, -10.0f, 0, w / 2);
            DrawPlane(image, p, { 0.0f, 0.0f, -1.0f }, -30.0f, w / 2, w);
            scene::Vec3 left, right, inner;
            const bool  a = scene::ReconstructNormal(p, image.View(), w / 2 - 1, h / 2, left);
            const bool  b = scene::ReconstructNormal(p, image.View(), w / 2, h / 2, right);
            const bool  c = scene::ReconstructNormal(p, image.View(), w / 4, h / 2, inner);
            Check(a && b && c, "pixels on both sides of a step have a normal");
            Check(a && AngleBetween(left, { 0.0f, 0.0f, -1.0f }) < 0.02f, "the last pixel of the near wall keeps the wall's normal, not the step's");
            Check(b && AngleBetween(right, { 0.0f, 0.0f, -1.0f }) < 0.02f, "the first pixel of the far wall keeps the wall's normal, not the step's");
        }

        {   // Sky and edges.
            Image image(w, h);
            scene::Vec3 n;
            Check(!scene::ReconstructNormal(p, image.View(), w / 2, h / 2, n), "the cleared buffer has no normal");
            DrawPlane(image, p, { 0.0f, 0.0f, -1.0f }, -10.0f, w / 2, w);
            Check(!scene::ReconstructNormal(p, image.View(), w / 4, h / 2, n), "sky next to nothing usable still has no normal");
            Check(scene::ReconstructNormal(p, image.View(), w / 2, h / 2, n) &&
                      AngleBetween(n, { 0.0f, 0.0f, -1.0f }) < 0.02f,
                  "a surface pixel next to the sky takes the normal from its inner side");
            Check(!scene::ReconstructNormal(p, image.View(), -1, 0, n) && !scene::ReconstructNormal(p, image.View(), 0, h, n),
                  "a pixel outside the image has no normal");
            Check(!scene::ReconstructNormal(scene::Projection{}, image.View(), 0, 0, n), "an invalid projection has no normal");
            Image one(1, 1);
            one.At(0, 0) = scene::RawDepth(p, 5.0f);
            Check(!scene::ReconstructNormal(p, one.View(), 0, 0, n), "a one-pixel image has no neighbours to make a normal of");
        }

        {   // Facing: whichever way a surface is drawn, the normal faces the camera.
            Image image(w, h);
            DrawPlane(image, p, { 0.3f, 0.2f, 0.93f }, 20.0f * 0.93f); // the plane's normal points away from the camera
            scene::Vec3 n;
            const bool  ok = scene::ReconstructNormal(p, image.View(), w / 2, h / 2, n);
            const scene::Vec3 at = Ray(p, w / 2, h / 2, w, h);
            Check(ok && Dot(n, at) < 0.0f, "the normal faces the camera even when the plane was given pointing away");
        }
    }
}

int main()
{
    TestLinearize();
    TestNormals();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
