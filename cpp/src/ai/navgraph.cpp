#include "navgraph.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <queue>

namespace nl {

int NavGraph::add(vec2 p, Zone z) {
    nodes.push_back({p, z, {}});
    int id = int(nodes.size() - 1);
    grid[key(int(std::floor(p.x / CELL)), int(std::floor(p.y / CELL)))].push_back(id);
    return id;
}

void NavGraph::link(int a, int b) {
    if (a == b) return;
    auto& na = nodes[size_t(a)].nb;
    if (std::find(na.begin(), na.end(), b) != na.end()) return;
    na.push_back(b);
    nodes[size_t(b)].nb.push_back(a);
}

template <class F> void NavGraph::forNear(vec2 p, float r, F f) const {
    int x0 = int(std::floor((p.x - r) / CELL)), x1 = int(std::floor((p.x + r) / CELL));
    int y0 = int(std::floor((p.y - r) / CELL)), y1 = int(std::floor((p.y + r) / CELL));
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++) {
            auto it = grid.find(key(x, y));
            if (it == grid.end()) continue;
            for (int id : it->second)
                if (length(nodes[size_t(id)].p - p) <= r) f(id);
        }
}

void NavGraph::build(const City& city) {
    nodes.clear();
    grid.clear();
    std::vector<int> ends;   // sidewalk run ends (candidates for crosswalks)
    for (size_t r = 0; r < city.roads.size(); r++) {
        auto& rd = city.roads[r];
        if (rd.highway) continue;   // no sidewalks on the interstate
        for (float sd : {-1.0f, 1.0f}) {
            int prevLast = -1;
            for (size_t i = 0; i + 1 < rd.pts.size(); i++) {
                vec2 a = rd.pts[i], b = rd.pts[i + 1], d = b - a;
                float l = length(d);
                if (l < 0.5f) continue;
                vec2 dir = d / l, n(-dir.y, dir.x);
                vec2 lane = a + n * ((rd.width * 0.5f + 2.0f) * sd);
                auto iv = city.openIntervals(int(r), lane, dir, l);
                for (size_t k = 0; k < iv.size(); k++) {
                    float t0 = iv[k].first + 0.8f, t1 = iv[k].second - 0.8f;
                    if (t1 <= t0) continue;
                    int cnt = std::max(1, int(std::ceil((t1 - t0) / 8.0f)));
                    int prev = -1, first = -1;
                    for (int j = 0; j <= cnt; j++) {
                        int id = add(lane + dir * (t0 + (t1 - t0) * float(j) / float(cnt)), Zone::Sidewalk);
                        if (prev >= 0) link(prev, id);
                        if (first < 0) first = id;
                        prev = id;
                    }
                    // continue around a bend of the same road
                    if (k == 0 && prevLast >= 0 && length(nodes[size_t(prevLast)].p - nodes[size_t(first)].p) < 14.0f) link(prevLast, first);
                    ends.push_back(first);
                    ends.push_back(prev);
                    prevLast = prev;
                }
            }
        }
    }
    // crosswalks: join sidewalk ends across intersections
    for (int e : ends) {
        vec2 p = nodes[size_t(e)].p;
        forNear(p, 26.0f, [&](int o) {
            if (o != e && nodes[size_t(o)].zone == Zone::Sidewalk && std::find(ends.begin(), ends.end(), o) != ends.end()) {
                if (length(nodes[size_t(o)].p - p) < 26.0f) link(e, o);
            }
        });
    }
    // beach and park grids
    size_t gridStart = nodes.size();
    for (auto& a : city.areas) {
        Zone z;
        if (a.type == "sand") z = Zone::Beach;
        else if (a.type == "grass" || a.type == "park") z = Zone::Park;
        else continue;
        vec2 mn(1e9f, 1e9f), mx(-1e9f, -1e9f);
        for (auto& p : a.pts) { mn = vec2(std::min(mn.x, p.x), std::min(mn.y, p.y)); mx = vec2(std::max(mx.x, p.x), std::max(mx.y, p.y)); }
        const float step = 10.0f;
        for (float x = mn.x + step * 0.5f; x < mx.x; x += step)
            for (float y = mn.y + step * 0.5f; y < mx.y; y += step) {
                vec2 p(x, y);
                if (!pointInPolygon(p, a.pts)) continue;
                std::string at = city.areaAt(p);
                if ((z == Zone::Beach && at != "sand") || (z == Zone::Park && at != a.type)) continue;
                if (city.onRoad(p, 4.5f)) continue;   // keep off roads and sidewalks
                add(p, z);
            }
    }
    for (size_t i = gridStart; i < nodes.size(); i++) {
        vec2 p = nodes[i].p;
        forNear(p, 14.5f, [&](int o) {
            if (size_t(o) >= gridStart) link(int(i), o);
            else if (length(nodes[size_t(o)].p - p) < 9.0f) link(int(i), o);   // step off the sidewalk
        });
    }
    std::fprintf(stderr, "nav: %zu nodes, %zu edges\n", nodes.size(), edgeCount());
}

size_t NavGraph::edgeCount() const {
    size_t e = 0;
    for (auto& n : nodes) e += n.nb.size();
    return e / 2;
}

int NavGraph::nearest(vec2 p, float maxDist) const {
    int best = -1;
    float bd = maxDist;
    forNear(p, maxDist, [&](int id) {
        float d = length(nodes[size_t(id)].p - p);
        if (d < bd) { bd = d; best = id; }
    });
    return best;
}

std::vector<int> NavGraph::path(int from, int to) const {
    std::vector<int> out;
    if (from < 0 || to < 0) return out;
    size_t n = nodes.size();
    std::vector<float> g(n, 1e30f);
    std::vector<int> came(n, -1);
    std::vector<char> closed(n, 0);
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    vec2 goal = nodes[size_t(to)].p;
    g[size_t(from)] = 0;
    open.push({length(nodes[size_t(from)].p - goal), from});
    int expanded = 0;
    while (!open.empty() && expanded < 20000) {
        int cur = open.top().second;
        open.pop();
        if (closed[size_t(cur)]) continue;
        closed[size_t(cur)] = 1;
        expanded++;
        if (cur == to) break;
        for (int nb : nodes[size_t(cur)].nb) {
            float ng = g[size_t(cur)] + length(nodes[size_t(nb)].p - nodes[size_t(cur)].p);
            if (ng < g[size_t(nb)]) {
                g[size_t(nb)] = ng;
                came[size_t(nb)] = cur;
                open.push({ng + length(nodes[size_t(nb)].p - goal), nb});
            }
        }
    }
    if (came[size_t(to)] < 0 && from != to) return out;
    for (int c = to; c >= 0; c = came[size_t(c)]) {
        out.push_back(c);
        if (c == from) break;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

int NavGraph::randomNear(Rng& rng, vec2 p, float rmin, float rmax, int zone) const {
    std::vector<int> cand;
    forNear(p, rmax, [&](int id) {
        float d = length(nodes[size_t(id)].p - p);
        if (d >= rmin && (zone < 0 || int(nodes[size_t(id)].zone) == zone)) cand.push_back(id);
    });
    if (cand.empty()) return nearest(p, rmax);
    return cand[rng.next() % cand.size()];
}

}  // namespace nl
