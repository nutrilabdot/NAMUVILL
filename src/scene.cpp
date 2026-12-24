#include "scene.hpp"

#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------- Canvas
static inline uint32_t premul(Color c, int a) {
    uint32_t r = ((c >> 16) & 255) * a / 255, g = ((c >> 8) & 255) * a / 255, b = (c & 255) * a / 255;
    return uint32_t(a) << 24 | r << 16 | g << 8 | b;
}
void Canvas::put(int x, int y, Color c, int a) {
    if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
    uint32_t s = premul(c, std::min(a, 255)), &d = px[size_t(y) * w + x];
    uint32_t ia = 255 - (s >> 24);
    if (!ia) { d = s; return; }
    uint32_t out = 0;
    for (int sh = 0; sh < 32; sh += 8) out |= (((s >> sh) & 255) + ((d >> sh) & 255) * ia / 255) << sh;
    d = out;
}
void Canvas::rect(int x, int y, int rw, int rh, Color c, int a) {
    for (int j = 0; j < rh; j++) for (int i = 0; i < rw; i++) put(x + i, y + j, c, a);
}
void Canvas::blit(const Canvas& s, int dx, int dy) {
    for (int j = 0; j < s.h; j++) for (int i = 0; i < s.w; i++) {
        uint32_t p = s.px[size_t(j) * s.w + i];
        int a = p >> 24, x = dx + i, y = dy + j;
        if (!a || x < 0 || y < 0 || x >= w || y >= h) continue;
        uint32_t &d = px[size_t(y) * w + x], out = 0, ia = 255 - a;
        for (int sh = 0; sh < 32; sh += 8) out |= (((p >> sh) & 255) + ((d >> sh) & 255) * ia / 255) << sh;
        d = out;
    }
}
void Canvas::tint(Color m) {
    uint32_t mr = (m >> 16) & 255, mg = (m >> 8) & 255, mb = m & 255;
    for (auto& p : px) if (p)
        p = (p & 0xFF000000u) | ((p >> 16) & 255) * mr / 255 << 16 | ((p >> 8) & 255) * mg / 255 << 8 | (p & 255) * mb / 255;
}
void Canvas::outline(Color c, int a) {
    std::vector<uint32_t> src = px;
    auto solid = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && (src[size_t(y) * w + x] >> 24) > 200; };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        if (!(src[size_t(y) * w + x] >> 24) && (solid(x - 1, y) || solid(x + 1, y) || solid(x, y - 1) || solid(x, y + 1)))
            put(x, y, c, a);
}

// ---------------------------------------------------------------- helpers
static unsigned hash(unsigned a, unsigned b = 0) {
    a = a * 374761393u + b * 668265263u;
    a = (a ^ (a >> 13)) * 1274126177u;
    return a ^ (a >> 16);
}
static const Color OUTLINE = 0x241c2e;
static const Kind PLAN[] = {
    Kind::House, Kind::Lantern, Kind::House, Kind::Well, Kind::Pine, Kind::Snowman, Kind::Bakery, Kind::Bench,
    Kind::House, Kind::Lantern, Kind::Market, Kind::Fence, Kind::House, Kind::Campfire, Kind::Windmill, Kind::Pine,
    Kind::Tower, Kind::House, Kind::Lantern, Kind::House, Kind::Pine, Kind::Market, Kind::House, Kind::Pine};
static constexpr int PLAN_N = sizeof(PLAN) / sizeof(PLAN[0]);

static int widthOf(Kind k, unsigned seed) {
    switch (k) {
        case Kind::House: return 26 + int(seed % 3) * 3;
        case Kind::Bakery: return 34;
        case Kind::Market: return 28;
        case Kind::Windmill: return 26;
        case Kind::Tower: return 18;
        case Kind::Well: return 16;
        case Kind::Snowman: return 13;
        case Kind::Campfire: return 15;
        case Kind::Bench: return 15;
        case Kind::Fence: return 22;
        case Kind::Pine: return 19;
        case Kind::Lantern: return 7;
    }
    return 20;
}

// ---------------------------------------------------------------- Scene
Scene::Scene(unsigned seed) : rng_(seed) { setPoints(0); }
float Scene::rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
double Scene::need(int i) { return i <= 0 ? 0 : std::floor(1.0 + 2.0 * std::pow(double(i - 1), 1.9)); }

Season Scene::season() const {
    int m = clock_.month;
    return m >= 3 && m <= 5 ? Season::Spring : m >= 6 && m <= 8 ? Season::Summer
         : m >= 9 && m <= 11 ? Season::Autumn : Season::Winter;
}
int Scene::treeHeight() const { return 20 + int(std::min(44.0, 1.6 * std::sqrt(points_))); }

void Scene::setWidth(int w) {
    w = std::max(w, 120);
    if (w == width_) return;
    width_ = w;
    parts_.clear();
    relayout();
}
void Scene::setAnchor(double a) {
    anchor_ = a >= 0 && a <= 1 ? a : a > 1 ? 1 : a < 0 ? 0 : .5;
    place();
}
// 나무 위치를 정하고 마을 전체를 그만큼 옮긴다. 마을이 화면 밖으로 나가지 않게 제한한다.
void Scene::place() {
    int lo = std::max(60, extL_) + 10, hi = width_ - std::max(60, extR_) - 10;
    if (lo > hi) lo = hi = (lo + hi) / 2;  // 화면을 다 채운 마을은 움직일 자리가 없다
    int ncx = std::clamp(int(std::lround(anchor_ * width_)), lo, hi), d = ncx - cx_;
    cx_ = ncx;
    for (auto& b : buildings_) b.x = cx_ + b.rel;
    if (d) {
        for (auto& v : villagers_) v.x = std::clamp(v.x + d, 6.f, width_ - 6.f);
        for (auto& p : parts_) if (p.kind) p.x += d;
        giftX_ += d;
    }
    dirty_ = true;
}
void Scene::setClock(const Clock& c) {
    float h = c.hour + c.minute / 60.f;
    float n = h < 6 ? 1 : h < 8 ? (8 - h) / 2 : h < 17 ? 0 : h < 19.5f ? (h - 17) / 2.5f : 1;
    int step = int(std::lround(n * 4));
    Season old = season();
    bool hol = holiday();
    clock_ = c;
    if (step != nightStep_ || old != season() || hol != holiday()) { nightStep_ = step; dirty_ = true; }
}
void Scene::setPoints(double p) {
    int oldH = treeHeight();
    points_ = std::max(0.0, p);
    int lv = 0;
    while (lv < 400 && need(lv) <= points_) lv++;
    if (lv != level_) { level_ = lv; relayout(); }
    if (treeHeight() != oldH) dirty_ = true;
}
void Scene::relayout() {
    size_t before = buildings_.size();
    buildings_.clear();
    extL_ = extR_ = 30;
    for (int i = 0; i < level_; i++) {
        unsigned s = hash(i + 7);
        Kind k = i < PLAN_N ? PLAN[i] : (s % 3 == 0 ? Kind::House : s % 3 == 1 ? Kind::Pine : Kind::Fence);
        int w = widthOf(k, s), gap = 3 + int(s >> 8) % 5;
        if (extL_ + extR_ + w > width_ - 8) break;  // 화면 끝까지 찼음
        if (extR_ <= extL_) { buildings_.push_back({k, 0, w, s, extR_}); extR_ += w + gap; }
        else { extL_ += w; buildings_.push_back({k, 0, w, s, -extL_}); extL_ += gap; }
    }
    place();
    if (before && buildings_.size() > before) {
        const auto& b = buildings_.back();
        for (int i = 0; i < 24; i++)
            parts_.push_back({float(b.x) + rnd(0, float(b.w)), GROUND - rnd(2, 30), rnd(-6, 6), rnd(-14, -2), rnd(.8f, 2), 0xffe27a, 2});
    }
    size_t want = size_t(std::min(16, 2 + level_ / 2));
    while (villagers_.size() < want) {
        Villager v;
        v.seed = hash(unsigned(villagers_.size()) + 91);
        v.x = std::clamp(rnd(float(cx_ - extL_), float(cx_ + extR_)), 8.f, width_ - 8.f);
        v.timer = rnd(0, 3);
        villagers_.push_back(v);
    }
    dirty_ = true;
}

void Scene::update(float dt) {
    dt = std::clamp(dt, 0.f, 0.5f);
    t_ += dt;
    shake_ = std::max(0.f, shake_ - dt);
    setPoints(points_ + dt / 60.0);

    float lo = float(cx_ - 60), hi = float(cx_ + 60);
    for (auto& b : buildings_) { lo = std::min(lo, float(b.x)); hi = std::max(hi, float(b.x + b.w)); }
    lo = std::max(lo, 8.f); hi = std::min(hi, width_ - 8.f);
    for (auto& v : villagers_) {
        if (v.held) continue;
        if (v.y > 0 || v.vy != 0) {
            v.vy -= 160 * dt;
            v.y += v.vy * dt;
            if (v.y <= 0) { v.y = 0; v.vy = 0; v.walking = false; v.timer = 1; }
            continue;
        }
        v.timer -= dt;
        if (v.timer <= 0) {
            v.walking = !v.walking;
            v.timer = v.walking ? rnd(3, 12) : rnd(1.5f, night() ? 14.f : 6.f);
            if (v.walking) v.dir = rnd(0, 1) < .5f ? -1 : 1;
        }
        if (v.walking) {
            v.x += v.dir * dt * (6 + v.seed % 4);
            v.phase += dt * 6;
            if (v.x < lo) { v.x = lo; v.dir = 1; }
            if (v.x > hi) { v.x = hi; v.dir = -1; }
        }
    }

    // 선물: 켜 둔 동안 주기적으로 낙하산을 타고 내려온다
    if (!gift_) {
        giftIn_ -= dt;
        if (giftIn_ <= 0) { gift_ = true; giftX_ = rnd(lo + 5, hi - 5); giftY_ = -14; }
    } else if (giftY_ < GROUND - 5) {
        giftY_ = std::min(float(GROUND - 5), giftY_ + 9 * dt);
    }

    // 계절 입자 (최대 개수를 폭에 비례해 제한)
    Season s = season();
    float rate = width_ / 960.f * (s == Season::Winter ? 5.f : s == Season::Summer ? (night() ? 1.5f : 0.f) : 1.6f);
    if (parts_.size() < 260 && rnd(0, 1) < rate * dt) {
        Particle p{rnd(0, float(width_)), 0, rnd(-2, 2), rnd(6, 11), 20, 0xffffff, 0};
        if (s == Season::Spring) p.c = 0xffb7d0;
        if (s == Season::Autumn) p.c = rnd(0, 1) < .5f ? 0xe08a3c : 0xc9543a;
        if (s == Season::Summer) p = {rnd(lo, hi), GROUND - rnd(6, 30), rnd(-3, 3), rnd(-2, 2), rnd(3, 6), 0xe8ff7a, 2};
        parts_.push_back(p);
    }
    for (auto& b : buildings_)
        if ((b.kind == Kind::House || b.kind == Kind::Bakery) && parts_.size() < 260 && rnd(0, 1) < dt * .7f) {
            int top = b.kind == Kind::Bakery ? 35 : 29 + int(b.seed >> 4) % 4;
            parts_.push_back({float(b.x + b.w - 7), float(GROUND - top), rnd(1, 2.5f), rnd(-6, -4), 3, 0xd9dde6, 1});
        }
    for (auto& p : parts_) {
        p.x += (p.vx + (p.kind == 0 ? std::sin(t_ + p.y * .2f) * 3 : 0)) * dt;
        p.y += p.vy * dt;
        p.life -= dt;
        if (p.kind == 0 && p.y > GROUND + 1) p.life = 0;
    }
    parts_.erase(std::remove_if(parts_.begin(), parts_.end(), [](const Particle& p) { return p.life <= 0; }), parts_.end());
}

// ---------------------------------------------------------------- 입력
int Scene::villagerAt(int x, int y) const {
    for (int i = int(villagers_.size()) - 1; i >= 0; i--) {
        const auto& v = villagers_[i];
        float fy = GROUND + 3 - v.y;
        if (std::abs(x - v.x) <= 5 && y <= fy + 1 && y >= fy - 13) return i;
    }
    return -1;
}
Hit Scene::hitTest(int x, int y) const {
    if (gift_ && std::abs(x - giftX_) <= 7 && y >= giftY_ - 12 && y <= giftY_ + 8) return Hit::Gift;
    if (villagerAt(x, y) >= 0) return Hit::Villager;
    int th = treeHeight(), dy = y - (GROUND - th);
    if (dy >= 0 && y <= GROUND && std::abs(x - cx_) <= 3 + dy * 2 / 5) return Hit::Tree;
    return Hit::None;
}
void Scene::press(int x, int y) {
    switch (hitTest(x, y)) {
        case Hit::Gift:
            for (int i = 0; i < 26; i++)
                parts_.push_back({giftX_, giftY_, rnd(-22, 22), rnd(-24, 4), rnd(.5f, 1.4f), Color(i % 2 ? 0xffe27a : 0xff7a8a), 2});
            gift_ = false;
            giftIn_ = rnd(15 * 60, 30 * 60);
            setPoints(points_ + 5);
            break;
        case Hit::Villager:
            held_ = villagerAt(x, y);
            villagers_[held_].held = true;
            villagers_[held_].vy = 0;
            parts_.push_back({villagers_[held_].x, GROUND - 14 - villagers_[held_].y, 0, -8, 1.2f, 0xff6b81, 3});
            break;
        case Hit::Tree: {
            shake_ = .6f;
            moving_ = true;  // 누른 채 끌면 마을이 따라온다
            grab_ = x - cx_;
            Season s = season();
            Color c = s == Season::Winter ? 0xffffff : s == Season::Spring ? 0xffb7d0 : s == Season::Summer ? 0x8fd06a : 0xe08a3c;
            int th = treeHeight();
            for (int i = 0; i < 14; i++) {
                float k = rnd(.15f, .9f);
                parts_.push_back({cx_ + rnd(-1, 1) * th * .35f * k, GROUND - th * (1 - k), rnd(-4, 4), rnd(12, 24), 6, c, 0});
            }
            break;
        }
        case Hit::None: break;
    }
}
void Scene::drag(int x, int y) {
    if (moving_) { setAnchor(double(x - grab_) / width_); return; }
    if (held_ < 0) return;
    auto& v = villagers_[held_];
    v.x = std::clamp(float(x), 6.f, width_ - 6.f);
    v.y = std::clamp(float(GROUND + 3 - y - 6), 0.f, float(H - 22));
}
void Scene::release() {
    moving_ = false;
    if (held_ < 0) return;
    auto& v = villagers_[held_];
    v.held = false;
    v.vy = v.y > 0 ? 0.f : 38.f;  // 제자리 클릭이면 폴짝 뛴다
    v.y = std::max(v.y, .01f);
    held_ = -1;
}

// ---------------------------------------------------------------- 그리기
void Scene::drawGround() {
    Season s = season();
    Color top = s == Season::Winter ? 0xf2f7ff : s == Season::Spring ? 0x8fcf6a : s == Season::Summer ? 0x5fae4e : 0xc79a4b;
    Color mid = s == Season::Winter ? 0xc6d7ee : s == Season::Spring ? 0x63a84f : s == Season::Summer ? 0x3f8a43 : 0x9a6f38;
    int lo = cx_ - 60, hi = cx_ + 60;
    for (auto& b : buildings_) { lo = std::min(lo, b.x); hi = std::max(hi, b.x + b.w); }
    lo = std::max(0, lo - 10); hi = std::min(width_, hi + 10);
    for (int x = lo; x < hi; x++) {
        int edge = std::min(x - lo, hi - 1 - x);
        int cut = edge < 2 ? 3 : edge < 5 ? 1 : 0;
        unsigned n = hash(x / 3, 5);
        for (int y = GROUND + cut; y < H; y++) {
            int d = y - GROUND;
            Color c = d < 2 + int(n % 2) ? top : d < 4 + int(n >> 4) % 2 ? mid : 0x6b4a3a;
            if (d >= 5 && hash(x, y) % 11 == 0) c = 0x8a6350;
            static_.put(x, y, c);
        }
        if (s != Season::Winter && hash(x, 77) % 6 == 0) static_.put(x, GROUND - 1, mid);
        if (s == Season::Spring && hash(x, 78) % 17 == 0) static_.put(x, GROUND - 1, hash(x) % 2 ? 0xffd34d : 0xff9ec4);
    }
}

void Scene::drawPine(Canvas& c, int cx, int base, int height, unsigned seed, bool main) {
    Season s = season();
    Color lightC = 0x4fa35a, midC = 0x2f7d4a, darkC = 0x1f5a42;
    if (s == Season::Spring) { lightC = 0x74bf62; midC = 0x43935a; }
    if (s == Season::Autumn && !main) { lightC = 0xe0a040; midC = 0xc4742f; darkC = 0x8f4a2a; }
    int trunk = std::max(3, height / 9), leaf = height - trunk;
    c.rect(cx - std::max(1, height / 22), base - trunk - 1, std::max(1, height / 22) * 2 + 1, trunk + 1, 0x7a4f35);
    int tiers = std::max(3, height / 11);
    float maxHalf = height * .36f;
    for (int y = 0; y < leaf; y++) {
        float f = float(y) / leaf * tiers;
        int k = int(f);
        float in = f - k;  // 층 안에서의 위치 0..1
        float half = maxHalf * (k * .75f + in * 1.55f + .15f) / (tiers * .75f + .95f);
        int hw = int(half + .5f);
        for (int x = -hw; x <= hw; x++) {
            unsigned n = hash(unsigned(x + 200) / 2 + seed, unsigned(y) / 2);
            float shade = float(x) / (hw + 1) * .6f + in * .55f + float(n % 100) / 100 * .5f;
            if (std::abs(x) == hw && in > .75f && (y + x) % 2) continue;  // 삐죽한 가지 끝
            Color col = shade < .28f ? lightC : shade < .75f ? midC : darkC;
            if (in < .13f && k > 0) col = darkC;  // 윗층 그림자
            if (s == Season::Winter && in > .32f) {
                int edge = hw - std::abs(x);
                if (edge < 2 + int(hash(k * 31 + (x > 0), seed) % 2) && in < .85f) col = x < 0 ? 0xffffff : 0xdbe8f8;
            }
            c.put(cx + x, base - height + y, col);
        }
        if (main && holiday() && in > .55f) {
            // 층마다 비스듬한 전구 줄
            for (int x = -hw + 2; x <= hw - 2; x++) {
                int garland = int(.62f * leaf / tiers + (x + hw) * .30f * (leaf / float(tiers)) / (2 * hw + 1));
                if (y - int(k * leaf / float(tiers)) == garland && (x + 100) % 3 == 0) {
                    static const Color bulbs[] = {0xff5d5d, 0xffd34d, 0x63d2ff, 0xff8fd8, 0x9cff7a};
                    ornaments_.push_back({cx + x, base - height + y, bulbs[hash(x + 50, k) % 5]});
                }
            }
        }
    }
}

void Scene::drawBuilding(const Building& b) {
    Canvas& c = static_;
    const int g = GROUND, x = b.x, w = b.w;
    Season sn = season();
    bool snow = sn == Season::Winter;
    unsigned s = b.seed;
    auto window = [&](int wx, int wy, int ww, int wh) {
        c.rect(wx - 1, wy - 1, ww + 2, wh + 2, 0x5a3d30);
        c.rect(wx, wy, ww, wh, 0x8fc4dc);
        c.put(wx, wy, 0xd8f0fa);
        if (night()) for (int j = 0; j < wh; j++) for (int i = 0; i < ww; i++) light(wx + i, wy + j, (i + j) % 3 ? 0xffd97a : 0xffefb0);
    };
    auto gable = [&](int gx, int gw, int bottom, int rows, Color roof, Color dark) {
        for (int j = 0; j < rows; j++) {
            int inset = (rows - 1 - j) * (gw / 2 - 3) / std::max(1, rows - 1);
            for (int i = inset; i < gw - inset; i++) {
                Color col = (j % 3 == 2 || (i + (j / 3) * 2) % 5 == 0) ? dark : roof;
                if (snow && j < 3 + int(hash(i / 3, s) % 3)) col = i < gw / 2 ? 0xffffff : 0xdfeaf8;
                if (snow && j == rows - 1 && hash(i / 2, s + 3) % 3) col = 0xf4f8ff;
                c.put(gx + i, bottom - rows + 1 + j, col);
            }
        }
    };
    auto plankWall = [&](int wx, int top, int ww, int wh, Color base, Color dark, Color beam) {
        for (int j = 0; j < wh; j++) for (int i = 0; i < ww; i++)
            c.put(wx + i, top + j, i > ww - 4 || j < 2 ? dark : base);
        c.rect(wx, top, 1, wh, beam); c.rect(wx + ww - 1, top, 1, wh, beam);
        c.rect(wx, g - 2, ww, 2, 0x8b8794);
        for (int i = 0; i < ww; i += 4) c.put(wx + i, g - 2, 0xa9a5b2);
    };

    switch (b.kind) {
        case Kind::House: {
            static const Color roofs[][2] = {{0xc8503f, 0x9c3a36}, {0x3f77a8, 0x2d5782}, {0x7a5aa6, 0x5a4181}, {0x3e8f7c, 0x2c6b60}, {0xd98a3a, 0xad6630}};
            static const Color walls[][2] = {{0xf3e3c3, 0xd8c19b}, {0xe9d2b4, 0xc9ac8a}, {0xf2ece0, 0xcfc6b8}};
            auto& r = roofs[(s >> 3) % 5];
            auto& wl = walls[(s >> 7) % 3];
            int wallH = 12 + int(s >> 4) % 4, roofH = 12;
            c.rect(x + w - 9, g - wallH - roofH - 1, 4, 9, 0x9a6a5c);
            c.rect(x + w - 10, g - wallH - roofH - 2, 6, 2, snow ? 0xffffff : 0x7c5248);
            plankWall(x + 3, g - wallH, w - 6, wallH, wl[0], wl[1], 0x7a5240);
            gable(x, w, g - wallH, roofH, r[0], r[1]);
            bool flip = s & 1;
            int dx = flip ? x + w - 11 : x + 6;
            c.rect(dx - 1, g - 9, 7, 9, 0x5a3d30);
            c.rect(dx, g - 8, 5, 8, 0xa0623c);
            c.put(dx + 4, g - 4, 0xffd34d);
            if (holiday()) { c.rect(dx + 1, g - 7, 3, 3, 0x3f9a52); c.put(dx + 2, g - 6, 0xa0623c); c.put(dx + 2, g - 4, 0xe04848); }
            window(flip ? x + 6 : x + w - 11, g - 9, 5, 4);
            if (w > 28) window(x + w / 2 - 1, g - wallH - 4, 3, 3);
            break;
        }
        case Kind::Bakery: {
            c.rect(x + w - 9, g - 34, 4, 9, 0x9a6a5c);
            c.rect(x + w - 10, g - 35, 6, 2, snow ? 0xffffff : 0x7c5248);
            plankWall(x + 3, g - 17, w - 6, 17, 0xf6dfc0, 0xddbf98, 0x7a5240);
            gable(x, w, g - 17, 13, 0x8a5a3c, 0x6b432e);
            for (int i = 0; i < w - 6; i++) for (int j = 0; j < 4; j++) {
                if (j == 3 && (i / 3) % 2) continue;
                c.put(x + 3 + i, g - 14 + j, (i / 3) % 2 ? 0xfdf6ee : 0xe0605a);
            }
            window(x + 6, g - 8, 11, 5);
            for (int i = 0; i < 3; i++) c.rect(x + 7 + i * 4, g - 5, 2, 2, 0xc98238);
            c.rect(x + w - 13, g - 10, 7, 10, 0x5a3d30);
            c.rect(x + w - 12, g - 9, 5, 9, 0x4f8a72);
            c.rect(x + w / 2 - 4, g - 23, 8, 5, 0xfff3d6);
            c.rect(x + w / 2 - 2, g - 22, 4, 3, 0xc98238);
            break;
        }
        case Kind::Lantern:
            c.rect(x + 3, g - 16, 1, 16, 0x3b3a4a);
            c.rect(x + 2, g - 1, 3, 1, 0x3b3a4a);
            c.rect(x + 1, g - 21, 5, 5, 0x3b3a4a);
            c.rect(x + 2, g - 20, 3, 3, 0xe9d9a0);
            c.rect(x + 2, g - 22, 3, 1, snow ? 0xffffff : 0x3b3a4a);
            if (night()) for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) light(x + 2 + i, g - 20 + j, 0xffe9a0);
            break;
        case Kind::Pine: drawPine(c, x + w / 2, g, 24 + int(s % 9), s, false); break;
        case Kind::Well:
            c.rect(x + 2, g - 7, 12, 7, 0x9d9aa8);
            for (int i = 0; i < 12; i++) if ((i + 1) % 4 == 0) c.rect(x + 2 + i, g - 5 + (i / 4) % 2 * 2, 1, 2, 0x75727f);
            c.rect(x + 1, g - 8, 14, 2, 0xb9b6c4);
            c.rect(x + 3, g - 17, 1, 9, 0x7a5240); c.rect(x + 12, g - 17, 1, 9, 0x7a5240);
            c.rect(x + 7, g - 16, 1, 4, 0xd8c19b); c.rect(x + 6, g - 12, 3, 3, 0x8a5a3c);
            gable(x, 16, g - 16, 6, 0xc8503f, 0x9c3a36);
            break;
        case Kind::Snowman:
            if (snow) {
                auto ball = [&](int bx, int by, int r) {
                    for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++)
                        if (i * i + j * j <= r * r + 1) c.put(bx + i, by + j, i + j > r / 2 ? 0xd3e1f3 : 0xffffff);
                };
                ball(x + 6, g - 4, 4); ball(x + 6, g - 11, 3);
                c.rect(x + 3, g - 9, 7, 1, 0xe04848); c.rect(x + 8, g - 8, 1, 3, 0xe04848);
                c.put(x + 5, g - 12, 0x241c2e); c.put(x + 7, g - 12, 0x241c2e); c.rect(x + 7, g - 11, 2, 1, 0xf08a3a);
                c.rect(x + 3, g - 15, 7, 1, 0x3b3a4a); c.rect(x + 4, g - 18, 5, 3, 0x3b3a4a);
                c.put(x + 1, g - 8, 0x7a5240); c.put(x, g - 9, 0x7a5240); c.put(x + 11, g - 8, 0x7a5240); c.put(x + 12, g - 9, 0x7a5240);
            } else {  // 눈이 없는 계절에는 꽃밭
                for (int i = 0; i < 4; i++) {
                    static const Color f[] = {0xff7a9c, 0xffd34d, 0xb58cff, 0xff9a52};
                    int fx = x + 1 + i * 3, fh = 4 + int(hash(i, s) % 3);
                    c.rect(fx + 1, g - fh, 1, fh, 0x4c9a4a);
                    c.rect(fx, g - fh - 2, 3, 3, f[i]); c.put(fx + 1, g - fh - 1, 0xfff3c0);
                }
            }
            break;
        case Kind::Bench:
            c.rect(x + 1, g - 8, 13, 2, 0xb07a4a); c.rect(x + 1, g - 5, 13, 2, 0x96633a);
            c.rect(x + 2, g - 8, 1, 8, 0x3b3a4a); c.rect(x + 12, g - 8, 1, 8, 0x3b3a4a);
            if (snow) c.rect(x + 1, g - 9, 13, 1, 0xffffff);
            break;
        case Kind::Market: {
            Color a = s & 1 ? 0x4c8fd0 : 0x46a06a;
            c.rect(x + 2, g - 17, 1, 17, 0x7a5240); c.rect(x + w - 3, g - 17, 1, 17, 0x7a5240);
            c.rect(x + 3, g - 7, w - 6, 7, 0xa0693f);
            for (int i = 3; i < w - 3; i += 5) c.rect(x + i, g - 7, 1, 7, 0x7a4c30);
            c.rect(x + 2, g - 8, w - 4, 2, 0xc58a55);
            static const Color goods[] = {0xe04848, 0xf2a33c, 0x7dbb4a, 0xd86aa0};
            for (int i = 0; i < 6; i++) c.rect(x + 5 + i * 3, g - 10 - int(hash(i, s) % 2), 2, 3, goods[(i + s) % 4]);
            for (int j = 0; j < 6; j++) for (int i = -j / 3; i < w + j / 3; i++) {
                if (j == 5 && ((i + 40) / 4) % 2) continue;
                c.put(x + i, g - 21 + j, j == 0 && snow ? 0xffffff : ((i + 40) / 4) % 2 ? 0xfdf6ee : a);
            }
            break;
        }
        case Kind::Windmill:
            for (int j = 0; j < 27; j++) {
                int hw = 6 + j / 7;
                for (int i = -hw; i <= hw; i++) c.put(x + 13 + i, g - 27 + j, i > hw - 4 ? 0xcabfae : (j % 6 == 5 && i % 5 == 0) ? 0xd9cfbf : 0xf0e8da);
            }
            gable(x + 5, 17, g - 27, 8, 0x3f77a8, 0x2d5782);
            c.rect(x + 11, g - 9, 5, 9, 0x8a5a3c);
            window(x + 12, g - 18, 3, 3);
            break;
        case Kind::Campfire:
            for (int i = 0; i < 5; i++) c.rect(x + 1 + i * 3, g - 1, 2, 1, 0x8b8794);
            c.rect(x + 3, g - 3, 9, 2, 0x7a4c30); c.rect(x + 5, g - 4, 5, 1, 0x96633a);
            break;
        case Kind::Tower:
            plankWall(x + 2, g - 36, 14, 36, 0xd9d3e0, 0xb0a8bd, 0x857d94);
            c.rect(x + 1, g - 37, 16, 2, 0x857d94);
            c.rect(x + 5, g - 33, 8, 8, 0x857d94); c.rect(x + 6, g - 32, 6, 6, 0xfff9e8);
            for (int j = 0; j < 13; j++) {
                int hw = 1 + j * 7 / 12;
                for (int i = -hw; i <= hw; i++) c.put(x + 8 + i, g - 50 + j, snow && (j < 3 || -i > hw - 2) ? 0xf4f8ff : i > hw / 2 ? 0x2d5782 : 0x3f77a8);
            }
            c.rect(x + 8, g - 52, 1, 2, 0xffd34d);
            window(x + 7, g - 20, 3, 5);
            c.rect(x + 5, g - 9, 7, 9, 0x5a3d30); c.rect(x + 6, g - 8, 5, 8, 0xa0623c);
            break;
        case Kind::Fence:
            c.rect(x, g - 5, w, 1, 0xb58457); c.rect(x, g - 3, w, 1, 0x96633a);
            for (int i = 1; i < w; i += 5) { c.rect(x + i, g - 7, 2, 7, 0xc7986a); if (snow) c.rect(x + i, g - 8, 2, 1, 0xffffff); }
            break;
    }
}

static const Color NIGHT[] = {0xffffff, 0xf0dcd8, 0xc8b8d4, 0xa0a4d0, 0x8c94c8};

void Scene::rebuildStatic() {
    static_.resize(width_, H);
    lights_.clear();
    ornaments_.clear();
    drawGround();
    for (auto& b : buildings_) drawBuilding(b);
    drawPine(static_, cx_, GROUND, treeHeight(), 3, true);
    static_.outline(OUTLINE, 215);
    if (nightStep_) static_.tint(NIGHT[nightStep_]);
    for (auto& l : lights_) static_.put(l.x, l.y, l.c);
    dirty_ = false;
}

void Scene::drawVillager(Canvas& out, const Villager& v) {
    static const Color coats[] = {0xd9534f, 0x4a7fc1, 0x5aa469, 0xe0a13a, 0x8e6bbf, 0x3fa3a3, 0xd9709b};
    static const Color hair[] = {0x4a3328, 0x8a5a34, 0x2a2430, 0xc98a45, 0xb9b3ae};
    static const Color skin[] = {0xf6cfae, 0xe5b48c, 0xb97f58, 0x8c5a3e};
    unsigned s = v.seed;
    Color coat = coats[s % 7], sk = skin[(s >> 5) % 4];
    tmp_.resize(13, 17);
    auto X = [&](int x) { return v.dir > 0 ? x : 12 - x; };
    auto R = [&](int x, int y, int w, int h, Color c) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) tmp_.put(X(x + i), y + j, c); };
    int step = v.held ? int(t_ * 10) % 2 : v.walking ? int(v.phase) % 2 : 0;
    int bob = v.walking && step ? 1 : 0;
    // 다리
    R(4, 13, 2, step ? 2 : 3, 0x3a3346);
    R(7, 13, 2, v.walking && !step ? 2 : 3, 0x3a3346);
    // 몸통, 팔
    R(4, 8 + bob, 5, 5, coat);
    R(4, 12, 5, 1, 0x3a3346);
    if (v.held) { R(3, 6, 1, 3, coat); R(9, 6, 1, 3, coat); }
    else R(6, 9 + bob, 1, 3, 0x2f2a3a);
    // 머리
    R(4, 4 + bob, 5, 4, sk);
    R(7, 5 + bob, 1, 1, 0x241c2e);
    R(4, 3 + bob, 5, 1, hair[(s >> 9) % 5]);
    R(4, 4 + bob, 1, 3, hair[(s >> 9) % 5]);
    if (holiday() && s % 3 != 2) {
        R(4, 2 + bob, 5, 2, 0xd8383f); R(5, 1 + bob, 3, 1, 0xd8383f); R(4, 3 + bob, 5, 1, 0xffffff); R(3, 1 + bob, 2, 1, 0xffffff);
    } else if (season() == Season::Winter) {
        R(4, 2 + bob, 5, 2, coats[(s >> 3) % 7]); R(4, 8 + bob, 5, 1, coats[(s >> 3) % 7]);
    } else if (s % 4 == 0) {
        R(3, 3 + bob, 7, 1, 0xe3c070); R(5, 2 + bob, 3, 1, 0xe3c070);
    }
    tmp_.outline(OUTLINE, 230);
    if (nightStep_) tmp_.tint(NIGHT[nightStep_]);
    out.blit(tmp_, int(std::lround(v.x)) - 6, int(std::lround(GROUND + 3 - v.y)) - 16);
}

void Scene::render(Canvas& out) {
    if (dirty_) rebuildStatic();
    if (out.w != width_ || out.h != H) out.resize(width_, H);
    out.px = static_.px;
    const int g = GROUND, top = g - treeHeight();

    if (shake_ > 0) {  // 나무 윗부분만 한 픽셀씩 흔든다
        int off = int(t_ * 14) % 2 ? 1 : -1, half = treeHeight() * 2 / 5 + 3;
        int x0 = std::max(1, cx_ - half), x1 = std::min(width_ - 2, cx_ + half);
        for (int y = std::max(0, top - 1); y < g - treeHeight() / 6; y++)
            for (int x = x0; x <= x1; x++) out.px[size_t(y) * width_ + x] = static_.px[size_t(y) * width_ + x - off];
    }
    for (size_t i = 0; i < ornaments_.size(); i++) {
        auto& o = ornaments_[i];
        bool on = (int(t_ * 1.6f) + int(i)) % 3 != 0;
        out.put(o.x, o.y, o.c, on ? 255 : 110);
        if (on) for (int d = 0; d < 4; d++) out.put(o.x + (d == 0) - (d == 1), o.y + (d == 2) - (d == 3), o.c, night() ? 90 : 45);
    }
    if (holiday()) {  // 별
        int y = top - 1;
        Color c = int(t_ * 2) % 4 ? 0xffe066 : 0xfff6c4;
        out.rect(cx_ - 3, y, 7, 1, c); out.rect(cx_ - 1, y - 2, 3, 5, c);
        out.put(cx_, y - 3, c); out.put(cx_ - 2, y + 2, c); out.put(cx_ + 2, y + 2, c); out.put(cx_, y, 0xffffff);
    }
    for (auto& b : buildings_) {
        if (b.kind == Kind::Windmill) {
            float a0 = t_ * .7f;
            int hx = b.x + 13, hy = g - 26;
            for (int k = 0; k < 4; k++) {
                float a = a0 + k * 1.5708f, dx = std::cos(a), dy = std::sin(a);
                for (float r = 1; r < 14; r += .5f) {
                    if (r > 4) for (float q = 1; q <= 3; q += .5f) out.put(int(std::lround(hx + dx * r - dy * q)), int(std::lround(hy + dy * r + dx * q)), 0xfaf3e6);
                    out.put(int(std::lround(hx + dx * r)), int(std::lround(hy + dy * r)), 0x6b4632);
                }
            }
            out.rect(hx - 1, hy - 1, 3, 3, 0x4a3328);
        } else if (b.kind == Kind::Campfire) {
            int f = int(t_ * 6), x = b.x + 7;
            for (int j = 0; j < 8; j++) {
                int hw = j < 5 ? 2 - (j > 3) : 0, sway = j > 3 ? (f + j) % 3 - 1 : 0;
                for (int i = -hw; i <= hw; i++) out.put(x + i + sway, g - 4 - j, j < 3 && !i ? 0xfff2a0 : j < 5 ? 0xffb03a : 0xf0603a);
            }
            if (night()) for (int j = -9; j <= 5; j++) for (int i = -12; i <= 12; i++) {
                int d = i * i + j * j * 2;
                if (d < 144) out.put(x + i, g - 5 + j, 0xffa040, (144 - d) / 4);
            }
        } else if (b.kind == Kind::Tower) {
            float m = clock_.minute / 60.f * 6.283f, h = (clock_.hour % 12 + clock_.minute / 60.f) / 12.f * 6.283f;
            float mx = b.x + 8.5f, my = g - 29.5f;
            for (float r = 0; r <= 2.6f; r += .5f) out.put(int(mx + std::sin(m) * r), int(my - std::cos(m) * r), 0x3b3a4a);
            for (float r = 0; r <= 1.6f; r += .5f) out.put(int(mx + std::sin(h) * r), int(my - std::cos(h) * r), 0xd8383f);
        } else if (b.kind == Kind::Lantern && night()) {
            for (int j = -7; j <= 7; j++) for (int i = -7; i <= 7; i++)
                if (i * i + j * j < 49) out.put(b.x + 3 + i, g - 19 + j, 0xffdc82, 49 - i * i - j * j);
        }
    }
    for (auto& v : villagers_) drawVillager(out, v);

    if (gift_) {
        int x = int(giftX_), y = int(giftY_);
        if (giftY_ < g - 5) {
            for (int j = 0; j < 5; j++) for (int i = -2 - j; i <= 2 + j; i++) if (std::abs(i) <= 6) out.put(x + i, y - 14 + j, (i + 9) / 3 % 2 ? 0xffffff : 0xe05a5a);
            for (int j = 0; j < 6; j++) { out.put(x - 5 + j * 2 / 3, y - 9 + j, 0xeeeeee, 200); out.put(x + 5 - j * 2 / 3, y - 9 + j, 0xeeeeee, 200); }
        }
        out.rect(x - 5, y - 4, 11, 10, OUTLINE);
        out.rect(x - 4, y - 3, 9, 8, 0xd8383f); out.rect(x - 4, y - 3, 9, 2, 0xf05a5a);
        out.rect(x, y - 3, 1, 8, 0xffe27a); out.rect(x - 4, y, 9, 1, 0xffe27a);
        out.rect(x - 2, y - 5, 2, 1, 0xffe27a); out.rect(x + 1, y - 5, 2, 1, 0xffe27a);
    }
    for (auto& p : parts_) {
        int x = int(p.x), y = int(p.y);
        if (p.kind == 1) {
            int a = int(p.life / 3 * 130), r = p.life < 1.8f ? 2 : 1;
            out.rect(x, y, r + 1, r, p.c, a);
        } else if (p.kind == 2) {
            int a = int(std::min(1.f, p.life) * 255);
            out.put(x, y, p.c, a);
            if (int(p.life * 5) % 2) { out.put(x - 1, y, p.c, a / 2); out.put(x + 1, y, p.c, a / 2); out.put(x, y - 1, p.c, a / 2); out.put(x, y + 1, p.c, a / 2); }
        } else if (p.kind == 3) {
            int a = int(std::min(1.f, p.life) * 255);
            out.rect(x - 2, y, 2, 2, p.c, a); out.rect(x + 1, y, 2, 2, p.c, a); out.rect(x - 1, y + 1, 3, 2, p.c, a); out.put(x, y + 3, p.c, a);
        } else {
            out.put(x, y, p.c, 235);
            if (hash(unsigned(p.vx * 100 + 500)) % 3 == 0) out.put(x + 1, y, p.c, 200);
        }
    }
}
