// SPDX-License-Identifier: GPL-3.0-or-later
// One map's lights made once from its file (see Pool.hpp).

#include "maplight/Pool.hpp"

#include <cstring>

namespace scene::maplight
{
    Plan MakePlan(const File& file)
    {
        Plan out;
        const auto consider = [&](const Record& r) {
            const Skip why = Rule(r, true);
            if (why == Skip::None)
                out.kept.push_back(&r);
            else
                ++out.skipped[static_cast<size_t>(why)];
        };
        for (const Record& r : file.points)
            consider(r);
        for (const Record& r : file.spots)
            consider(r);
        for (const Record* r : out.kept)
            out.animated += (r->animation >= 0 && static_cast<size_t>(r->animation) < file.animations.size() &&
                             file.animations[static_cast<size_t>(r->animation)].function != 0)
                                ? 1
                                : 0;
        return out;
    }

    bool Pool::Matches(const Plan& plan) const
    {
        if (plan.kept.size() != made.size())
            return false;
        for (size_t i = 0; i < made.size(); ++i)
        {
            const Record& r = *plan.kept[i];
            const Vec3 colour = Colour(r, 1.0f);
            if (made[i].seed != r.id || made[i].animation != r.animation || starts[i] != r.attenuationStart || ends[i] != r.attenuationEnd ||
                lights[i].position.x != r.position.x || lights[i].position.y != r.position.y || lights[i].position.z != r.position.z ||
                made[i].colour.x != colour.x || made[i].colour.y != colour.y || made[i].colour.z != colour.z ||
                spot[i] != (r.spot ? 1 : 0))
                return false;
        }
        return true;
    }

    std::unique_ptr<Pool> MakePool(const Plan& plan)
    {
        if (plan.kept.empty())
            return nullptr;
        const size_t count = plan.kept.size();
        auto pool = std::make_unique<Pool>();
        pool->keepable = count <= 0xFFFF;
        pool->lights = std::make_unique<SceneLight[]>(count);
        pool->made.resize(count);
        std::vector<Vec3> positions(count);
        for (size_t i = 0; i < count; ++i)
        {
            const Record& r = *plan.kept[i];
            SceneLight& l = pool->lights[i];
            std::memset(&l, 0, sizeof(l));
            l.type = 1;
            l.visible = 1;
            l.position = r.position;
            const Attenuation a = Attenuate(r.attenuationStart, r.attenuationEnd);
            l.constant = a.constant;
            l.linear = a.linear;
            l.quadratic = a.quadratic;
            pool->made[i] = {Colour(r, 1.0f), r.animation, r.id};
            l.colour = pool->made[i].colour;
            positions[i] = r.position;
            pool->starts.push_back(r.attenuationStart);
            pool->ends.push_back(r.attenuationEnd);
            pool->brightness.push_back(Brightness(pool->made[i].colour));
            pool->cones.push_back(r.spot ? SpotCone(r) : Cone{});
            pool->spot.push_back(r.spot ? 1 : 0);
        }
        pool->reach.Build(positions, pool->ends);
        return pool;
    }
}
