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
void Canvas::tint(Color m, int x, int y, int rw, int rh) {
    uint32_t mr = (m >> 16) & 255, mg = (m >> 8) & 255, mb = m & 255;
    for (int j = std::max(0, y); j < std::min(h, y + rh); j++) for (int i = std::max(0, x); i < std::min(w, x + rw); i++) {
        uint32_t& p = px[size_t(j) * w + i];
        p = (p & 0xFF000000u) | ((p >> 16) & 255) * mr / 255 << 16 | ((p >> 8) & 255) * mg / 255 << 8 | (p & 255) * mb / 255;
    }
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
static Color mul(Color c, Color m) {
    return ((c >> 16) & 255) * ((m >> 16) & 255) / 255 << 16 | ((c >> 8) & 255) * ((m >> 8) & 255) / 255 << 8 | (c & 255) * (m & 255) / 255;
}
// 방이 늘어나는 순서. 첫 방이 기준점이고 이후 오른쪽, 왼쪽으로 번갈아 붙는다.
static const Kind PLAN[] = {
    Kind::Office, Kind::Kitchen, Kind::Bedroom, Kind::Living, Kind::Office, Kind::Sunroom, Kind::Pantry, Kind::Bedroom,
    Kind::Office, Kind::Library, Kind::Meeting, Kind::Game, Kind::Office, Kind::Bath, Kind::Bedroom, Kind::Living,
    Kind::Office, Kind::Kitchen, Kind::Sunroom, Kind::Bedroom};
static constexpr int PLAN_N = sizeof(PLAN) / sizeof(PLAN[0]);

static int widthOf(Kind k) {
    switch (k) {
        case Kind::Office: return 60;
        case Kind::Kitchen: return 62;
        case Kind::Bedroom: return 46;
        case Kind::Living: return 70;
        case Kind::Sunroom: return 44;
        case Kind::Pantry: return 42;
        case Kind::Library: return 44;
        case Kind::Meeting: return 60;
        case Kind::Game: return 56;
        case Kind::Bath: return 38;
    }
    return 40;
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

// ---------------------------------------------------------------- 하루 일과
Slot Scene::slotAt(int m) const {
    if (m >= 23 * 60) return Slot::Sleep;
    if (weekend()) return m < 8 * 60 ? Slot::Sleep : m < 10 * 60 ? Slot::Morning : m / 60 == 12 ? Slot::Lunch : Slot::Evening;
    int ws = workStart_ * 60;
    if (m < ws - 120) return Slot::Sleep;
    if (m < ws) return Slot::Morning;
    if (m / 60 == 12) return Slot::Lunch;
    return m < ws + 9 * 60 ? Slot::Work : Slot::Evening;
}
// 모두가 같은 순간에 움직이지 않도록 사람마다 0~11분 일찍 출근하고 늦게 퇴근한다.
Slot Scene::slotOf(const Person& p) const {
    int m = clock_.hour * 60 + clock_.minute, off = int(p.seed % 12), ws = workStart_ * 60;
    return slotAt(m < ws ? m + off : std::max(ws, m - off));
}
bool Scene::lit(Kind k) const {
    int m = clock_.hour * 60 + clock_.minute;
    bool late = m >= (workStart_ + 9) * 60 + 20;
    switch (slot_) {
        case Slot::Sleep: return false;
        case Slot::Work: case Slot::Lunch: return k != Kind::Bedroom && k != Kind::Bath;
        case Slot::Morning: return k == Kind::Kitchen || k == Kind::Bedroom || k == Kind::Bath || k == Kind::Pantry
                                || (k == Kind::Office && !weekend() && m >= workStart_ * 60 - 20);
        case Slot::Evening:
            if (k == Kind::Office || k == Kind::Meeting) return !weekend() && !late;
            return k != Kind::Bedroom || m >= 21 * 60;
    }
    return true;
}
static const Color NIGHT[] = {0xffffff, 0xf0dcd8, 0xc8b8d4, 0xa0a4d0, 0x8c94c8};
static const Color DARK[] = {0xffffff, 0xe0d4dc, 0xa8a0c4, 0x7078a8, 0x5a6296};
Color Scene::tintAt(float x) const {
    if (!nightStep_) return 0xffffff;
    for (auto& r : rooms_) if (x >= r.x && x < r.x + r.w) return lit(r.kind) ? 0xfff4e0 : DARK[nightStep_];
    return NIGHT[nightStep_];
}
int Scene::stage(const Plant& p) const {  // 실제 날짜로 자란다: 10~18일에 한 번 싹에서 꽃까지
    int cycle = 10 + int(p.seed % 9);
    return ((clock_.day + int((p.seed >> 8) % 97)) % cycle) * 5 / cycle;
}

void Scene::setWidth(int w) {
    w = std::max(w, 120);
    if (w == width_) return;
    width_ = w;
    parts_.clear();
    settled_ = false;
    relayout();
}
void Scene::setAnchor(double a) {
    anchor_ = a >= 0 && a <= 1 ? a : a > 1 ? 1 : a < 0 ? 0 : .5;
    place();
}
// 기준점을 정한다. 집이 화면 밖으로 나가지 않게 제한한다.
void Scene::place() {
    int lo = extL_ + YARD, hi = width_ - extR_ - YARD;
    if (lo > hi) lo = hi = (lo + hi) / 2;  // 화면을 다 채운 집은 움직일 자리가 없다
    int ncx = std::clamp(int(std::lround(anchor_ * width_)), lo, hi), d = ncx - cx_;
    cx_ = ncx;
    if (d) for (auto& p : parts_) if (p.kind) p.x += d;
    if (d) dirty_ = true;
}
void Scene::setClock(const Clock& c) {
    float h = c.hour + c.minute / 60.f;
    float n = h < 6 ? 1 : h < 8 ? (8 - h) / 2 : h < 17 ? 0 : h < 19.5f ? (h - 17) / 2.5f : 1;
    int step = int(std::lround(n * 4));
    Season old = season();
    bool hol = holiday();
    clock_ = c;
    slot_ = slotAt(c.hour * 60 + c.minute);
    unsigned mask = 0;
    for (int k = 0; k <= int(Kind::Bath); k++) mask |= unsigned(lit(Kind(k))) << k;
    if (step != nightStep_ || old != season() || hol != holiday() || mask != litMask_) dirty_ = true;
    nightStep_ = step;
    litMask_ = mask;
}
void Scene::setWorkStart(int hour) {
    workStart_ = std::clamp(hour, 6, 11);
    setClock(clock_);
}
void Scene::setIdle(float seconds) {
    bool a = seconds >= AWAY;
    if (a == away_) return;
    away_ = a;
    if (!settled_) return;
    for (auto& p : people_) {
        if (p.gone || p.held || p.slot != Slot::Work) continue;
        if (a) { if (p.arrived) p.timer = std::min(p.timer, rnd(0, 12)); }
        else if (p.act != Act::Work || p.slack) p.alert = rnd(.8f, 1.8f);  // 들켰다!
    }
}
void Scene::setPoints(double p) {
    points_ = std::max(0.0, p);
    int lv = level_ > 0 && need(level_ - 1) <= points_ ? level_ : 0;
    while (lv < 400 && need(lv) <= points_) lv++;
    if (lv != level_) { level_ = lv; relayout(); }
}

void Scene::relayout() {
    size_t before = rooms_.size();
    const auto oldSpots = spots_;
    rooms_.clear(); spots_.clear(); perches_.clear();
    plants_.clear();
    int count = level_ < 3 ? 3 : 3 + (level_ - 1) / 2, beds = 0, desks = 0, bedrooms = 0;
    extL_ = widthOf(PLAN[0]) / 2; extR_ = widthOf(PLAN[0]) - extL_;
    for (int i = 0; i < count; i++) {
        unsigned s = hash(i + 7);
        Kind k = i < PLAN_N ? PLAN[i] : PLAN[s % PLAN_N];
        int w = widthOf(k), x = -extL_;
        if (i) {
            if (extL_ + extR_ + w > width_ - 2 * YARD - 6) break;  // 화면 끝까지 찼음
            if (extR_ <= extL_) { x = extR_; extR_ += w; } else { extL_ += w; x = -extL_; }
        }
        int since = level_ - (i < 3 ? 0 : 2 * i - 5);  // 방이 생긴 뒤 지난 레벨
        bool bunk = k == Kind::Bedroom && (bedrooms++ > 0 || level_ >= 6);
        rooms_.push_back({k, x, w, s, std::clamp(since / 3, 0, 3), bunk});
        furnish(i);
    }
    for (auto& s : spots_) { beds += s.act == Act::Sleep; desks += s.act == Act::Work; }
    if (settled_ && rooms_.size() > before) {
        const auto& r = rooms_.back();
        for (int i = 0; i < 30; i++)
            parts_.push_back({float(cx_ + r.x) + rnd(0, float(r.w)), FLOOR - rnd(2, 40), rnd(-6, 6), rnd(-14, -2), rnd(.8f, 2), 0xffe27a, 2});
    }
    size_t want = size_t(std::min({14, 2 + level_ / 2, desks}));
    if (want < people_.size()) { people_.resize(want); held_ = -1; }
    while (people_.size() < want) {
        Person p;
        p.seed = hash(unsigned(people_.size()) + 91);
        p.x = float(extR_ + YARD - 4);  // 새 사람은 바깥에서 들어온다
        p.gone = p.arrived = true;
        people_.push_back(p);
    }
    for (size_t i = 0; i < people_.size(); i++) {
        people_[i].resident = i % 2 == 0 && int(i / 2) < beds;
        // 집이 바뀌어도 쓰던 자리는 그대로 쓴다
        int& at = people_[i].spot;
        if (at < 0) continue;
        const Spot was = oldSpots[size_t(at)];
        auto it = std::find_if(spots_.begin(), spots_.end(), [&](const Spot& s) { return s.act == was.act && s.x == was.x && s.lift == was.lift; });
        at = it == spots_.end() ? -1 : int(it - spots_.begin());
    }
    while (cats_.size() < size_t(level_ >= 12 ? 2 : 1)) {
        Cat c;
        c.seed = unsigned(cats_.size());
        c.timer = rnd(2, 8);
        cats_.push_back(c);
    }
    place();
    dirty_ = true;
}

// 방마다 사람이 쓰는 자리, 고양이가 앉는 곳, 화분을 놓는다. 좌표는 drawRoom 의 가구와 맞춘다.
void Scene::furnish(int index) {
    const Room& r = rooms_[index];
    auto spot = [&](Act a, Pose p, int x, int dir, int lift = 0) { spots_.push_back({a, p, r.x + x, dir, lift, index}); };
    auto perch = [&](int x, int h) { perches_.push_back({r.x + x, h, 0}); };
    auto pot = [&](int x, int base) { plants_.push_back({r.x + x, base, hash(unsigned(index * 16 + x), unsigned(base)), 0}); };
    switch (r.kind) {
        case Kind::Office:
            spot(Act::Work, Pose::Sit, 9, 1); spot(Act::Work, Pose::Sit, 37, 1);
            perch(17, 7);
            if (r.deco > 0) pot(33, FLOOR - 18);
            break;
        case Kind::Kitchen:
            spot(Act::Eat, Pose::Sit, 40, 1); spot(Act::Eat, Pose::Sit, 56, -1); spot(Act::Cook, Pose::Stand, 25, 1);
            perch(17, 10);
            if (r.deco > 1) pot(48, FLOOR - 16);
            break;
        case Kind::Bedroom:
            spot(Act::Sleep, Pose::Lie, 9, 1, 0);
            if (r.bunk) spot(Act::Sleep, Pose::Lie, 9, 1, 13);
            else perch(22, 7);
            if (r.deco > 0) pot(39, FLOOR - 16);
            break;
        case Kind::Living:
            spot(Act::Relax, Pose::Sit, 13, 1, 2); spot(Act::Relax, Pose::Sit, 23, 1, 2);
            perch(27, 12);
            if (r.deco > 1) pot(65, FLOOR - 1);
            break;
        case Kind::Sunroom:
            spot(Act::Water, Pose::Stand, 21, r.seed & 1 ? 1 : -1);
            for (int i = 0; i < 4; i++) pot(7 + i * 10, FLOOR - 8);
            for (int i = 0; i < 1 + r.deco; i++) pot(12 + i * 7, FLOOR - 19);
            perch(31, 7);
            break;
        case Kind::Pantry:
            spot(Act::Coffee, Pose::Stand, 13, -1); spot(Act::Coffee, Pose::Stand, 26, 1);
            if (r.deco > 0) pot(20, FLOOR - 11);
            break;
        case Kind::Library:
            spot(Act::Read, Pose::Stand, 13, -1); spot(Act::Read, Pose::Sit, 35, -1, 1);
            perch(20, 22);
            break;
        case Kind::Meeting:
            spot(Act::Meet, Pose::Sit, 11, 1); spot(Act::Meet, Pose::Sit, 49, -1);
            spot(Act::Meet, Pose::Stand, 24, 1); spot(Act::Meet, Pose::Stand, 36, -1);
            if (r.deco > 0) pot(55, FLOOR - 1);
            break;
        case Kind::Game:
            spot(Act::Play, Pose::Stand, 17, -1); spot(Act::Play, Pose::Stand, 26, 1); spot(Act::Play, Pose::Stand, 51, -1);
            break;
        case Kind::Bath:
            spot(Act::Bathe, Pose::Tub, 11, 1);
            if (r.deco > 0) pot(31, FLOOR - 11);
            break;
    }
    // 지붕 위 화분
    if (r.kind != Kind::Sunroom) {
        pot(6, ROOF - 1);
        if (r.deco > 1) pot(13, ROOF - 1);
    }
}

// 처음 켰을 때나 화면이 바뀌었을 때는 걸어가지 않고 바로 제자리에 놓는다.
void Scene::settle() {
    settled_ = true;
    for (auto& p : people_) p.spot = -1;
    for (auto& p : people_) {
        if (p.held) continue;
        p.slot = slotOf(p);
        p.alert = p.y = p.vy = 0;
        p.gone = false;
        think(p);
        p.x = p.goal;
        arrive(p);
        p.timer *= rnd(.2f, 1);
    }
    for (auto& c : cats_) {
        c.steps.clear();
        bool roof = c.seed == 0 && !night();
        if (roof || perches_.empty()) { c.y = roof ? FLOOR - ROOF : 0; c.x = rnd(16, 28); }
        else { auto& p = perches_[size_t(rnd(0, float(perches_.size()) - .01f))]; c.x = float(p.x); c.y = float(p.y); }
    }
}

void Scene::think(Person& p, bool toDesk) {
    bool away = away_ && p.slot == Slot::Work;
    bool offDuty = weekend() || p.slot == Slot::Sleep || p.slot == Slot::Morning || p.slot == Slot::Evening;
    p.run = toDesk;
    p.slack = 0;
    int self = int(&p - people_.data());
    auto go = [&](Act a, int spot, float x) {
        bool stay = p.arrived && !p.gone && spot >= 0 && spot == p.spot;
        if (p.gone && a != Act::Out) { p.gone = false; p.x = float(extR_ + YARD - 4); }
        p.act = a; p.spot = spot; p.goal = x; p.arrived = stay;
        if (away && a == Act::Work) p.slack = rnd(0, 1) < .6f ? 1 : 2;
        if (stay) arrive(p);
    };
    if (!p.resident && offDuty) return go(Act::Out, -1, float(extR_ + YARD - 4));

    struct Want { Act a; float w; };
    std::vector<Want> wants;
    wants.reserve(8);
    if (toDesk) wants = {{Act::Work, 1}};
    else switch (p.slot) {
        case Slot::Sleep: wants = {{Act::Sleep, 1}}; break;
        case Slot::Morning: wants = {{Act::Eat, 4}, {Act::Cook, 1}, {Act::Bathe, 1}, {Act::Coffee, 1}, {Act::Water, 1}}; break;
        case Slot::Work:
            if (away) wants = {{Act::Work, 4}, {Act::Relax, 2}, {Act::Play, 3}, {Act::Coffee, 1.5f}, {Act::Read, 1}, {Act::Eat, 1}};
            else wants = {{Act::Work, 9}, {Act::Meet, 1}, {Act::Coffee, 1}, {Act::Read, .3f}};
            break;
        case Slot::Lunch: wants = {{Act::Eat, 6}, {Act::Cook, 1}, {Act::Coffee, 2}, {Act::Relax, 1.5f}, {Act::Play, 1}, {Act::Read, 1}};
            if (!p.resident) wants.push_back({Act::Out, 2});  // 밖에서 먹고 온다
            break;
        case Slot::Evening: wants = {{Act::Relax, 4}, {Act::Play, 2}, {Act::Read, 2}, {Act::Eat, clock_.hour < 20 ? 3.f : .3f}, {Act::Cook, 1}, {Act::Bathe, 1}, {Act::Water, 1}}; break;
    }
    // 비어 있는 자리 중에서 고르되 가까운 곳을 선호한다.
    std::vector<std::pair<int, float>> open;
    float total = 0;
    for (auto& w : wants) {
        if (w.a == Act::Out) { open.push_back({-1, w.w}); total += w.w; continue; }
        size_t first = open.size();
        float sum = 0;
        for (int i = 0; i < int(spots_.size()); i++) {
            if (spots_[i].act != w.a) continue;
            bool used = false;
            for (int k = 0; k < int(people_.size()); k++) used |= k != self && people_[k].spot == i;
            if (used) continue;
            float near = 1 / (40 + std::abs(spots_[i].x - p.x));
            open.push_back({i, near}); sum += near;
        }
        for (size_t i = first; i < open.size(); i++) open[i].second *= w.w / sum;
        if (sum > 0) total += w.w;
    }
    if (open.empty()) return go(Act::Wander, -1, rnd(float(6 - extL_), float(extR_ - 6)));
    float pick = rnd(0, total);
    int chosen = open.back().first;
    for (auto& o : open) if ((pick -= o.second) <= 0) { chosen = o.first; break; }
    if (chosen < 0) return go(Act::Out, -1, float(extR_ + YARD - 4));
    Act a = spots_[chosen].act;
    go(a, chosen, float(spots_[chosen].x));
    if (a == Act::Meet)  // 회의는 혼자 하지 않는다: 일하던 동료를 부른다
        for (auto& q : people_)
            if (&q != &p && q.arrived && q.act == Act::Work && !q.held && !q.alert && rnd(0, 1) < .6f) q.timer = std::min(q.timer, -1.f);
}
void Scene::arrive(Person& p) {
    p.arrived = true;
    p.run = false;
    if (p.act == Act::Out) { p.gone = true; p.timer = 1e9f; return; }
    if (p.spot >= 0) p.dir = spots_[p.spot].dir;
    switch (p.act) {
        case Act::Sleep: p.timer = 1e9f; break;
        case Act::Work: p.timer = p.slack ? rnd(25, 70) : rnd(50, 180); break;
        case Act::Coffee: case Act::Cook: case Act::Water: p.timer = rnd(10, 25); break;
        case Act::Wander: p.timer = rnd(2, 8); break;
        default: p.timer = rnd(30, 80);
    }
}
void Scene::updatePerson(Person& p, float dt) {
    if (p.held) return;
    if (p.y > 0 || p.vy != 0) {
        p.vy -= 160 * dt;
        p.y += p.vy * dt;
        if (p.y <= 0) p.y = p.vy = 0;
        return;
    }
    if (p.alert > 0) {
        p.alert -= dt;
        if (p.alert <= 0) { p.alert = 0; think(p, p.slot == Slot::Work); }
        return;
    }
    Slot s = slotOf(p);
    if (s != p.slot) {
        p.slot = s;
        if (p.arrived) p.timer = rnd(0, 8); else think(p);
    }
    if (p.arrived) {
        if ((p.timer -= dt) > 0) return;
        if (p.timer < -.9f && p.slot == Slot::Work && !away_) {  // 회의에 불려 간다
            for (int i = 0; i < int(spots_.size()); i++) {
                if (spots_[i].act != Act::Meet) continue;
                bool used = false;
                for (auto& q : people_) used |= q.spot == i;
                if (!used) { p.act = Act::Meet; p.spot = i; p.goal = float(spots_[i].x); p.arrived = false; return; }
            }
            p.timer = rnd(30, 90);
            return;
        }
        think(p);
        return;
    }
    float d = p.goal - p.x, v = (p.run ? 42.f : 13.f + p.seed % 6) * dt;
    if (std::abs(d) <= v) { p.x = p.goal; arrive(p); return; }
    p.dir = d < 0 ? -1 : 1;
    p.x += p.dir * v;
    p.phase += dt * (p.run ? 14 : 7);
}

// 고양이의 다음 행동을 걷기와 뛰어오르기의 목록으로 만든다.
void Scene::planCat(Cat& c) {
    const float roof = FLOOR - ROOF, stairs = float(-extL_ - 9);
    bool onRoof = c.y >= roof - 1;
    c.asleep = false;
    float r = rnd(0, 1);
    if (r < (night() ? .55f : .3f)) { c.asleep = true; c.timer = rnd(30, 120); return; }
    if (onRoof && r < .7f) { c.steps.push_back({false, rnd(float(-extL_), float(extR_)), roof}); return; }
    if (onRoof) {  // 왼쪽 바깥 계단으로 내려온다
        c.steps = {{false, float(-extL_ - 3), roof}, {true, stairs, 24}, {true, stairs + 3, 12}, {true, stairs, 0}};
        c.steps.push_back({false, rnd(float(6 - extL_), 0), 0});
        return;
    }
    if (c.y > 0) c.steps.push_back({true, c.x + (c.x > 0 ? -8 : 8), 0});
    if (r < .45f) {
        c.steps.push_back({false, stairs, 0});
        c.steps.push_back({true, stairs + 3, 12});
        c.steps.push_back({true, stairs, 24});
        c.steps.push_back({true, float(-extL_ - 3), roof});
        c.steps.push_back({false, rnd(float(-extL_), float(extR_)), roof});
    } else if (r < .8f && !perches_.empty()) {
        auto& p = perches_[size_t(rnd(0, float(perches_.size()) - .01f))];
        c.steps.push_back({false, float(p.x) - 7, 0});
        c.steps.push_back({true, float(p.x), float(p.y)});
    } else c.steps.push_back({false, rnd(float(6 - extL_), float(extR_ - 6)), 0});
}
void Scene::updateCat(Cat& c, float dt) {
    if (c.steps.empty()) {
        if ((c.timer -= dt) <= 0) { c.timer = rnd(4, 18); planCat(c); }
        return;
    }
    auto s = c.steps.front();
    if (s.x != c.x) c.dir = s.x < c.x ? -1 : 1;
    bool done = false;
    if (s.hop) {
        if (c.hop == 0) { c.x0 = c.x; c.y0 = c.y; }
        c.hop = std::min(1.f, c.hop + dt * 2.2f);
        c.x = c.x0 + (s.x - c.x0) * c.hop;
        c.y = c.y0 + (s.y - c.y0) * c.hop + 7 * 4 * c.hop * (1 - c.hop) * .8f;
        if (c.hop >= 1) { c.hop = 0; c.x = s.x; c.y = s.y; done = true; }
    } else {
        float v = 15 * dt;
        c.phase += dt * 7;
        if (std::abs(s.x - c.x) <= v) { c.x = s.x; done = true; } else c.x += c.dir * v;
    }
    if (done) c.steps.erase(c.steps.begin());
}

void Scene::update(float dt) {
    dt = std::clamp(dt, 0.f, 0.5f);
    t_ += dt;
    shake_ = std::max(0.f, shake_ - dt);
    setPoints(points_ + dt / 60.0);
    if (!settled_) settle();
    for (auto& p : people_) updatePerson(p, dt);
    for (auto& c : cats_) updateCat(c, dt);
    for (auto& p : plants_) p.wet = std::max(0.f, p.wet - dt);
    for (auto& p : people_)  // 물 주는 사람 곁의 화분이 젖는다
        if (p.act == Act::Water && p.arrived) for (auto& q : plants_)
            if (q.base > ROOF && std::abs(q.x - (p.x + p.dir * 9)) < 5) q.wet = std::max(q.wet, .5f);

    // 선물: 켜 둔 동안 주기적으로 낙하산을 타고 지붕에 내려온다
    if (!gift_) {
        giftIn_ -= dt;
        if (giftIn_ <= 0) { gift_ = true; giftX_ = rnd(float(8 - extL_), float(extR_ - 8)); giftY_ = -14; }
    } else if (giftY_ < ROOF - 6) {
        giftY_ = std::min(float(ROOF - 6), giftY_ + 9 * dt);
    }

    // 계절 입자 (최대 개수를 폭에 비례해 제한)
    Season s = season();
    float rate = width_ / 960.f * (s == Season::Winter ? 5.f : s == Season::Summer ? (night() ? 1.5f : 0.f) : 1.6f);
    if (parts_.size() < 260 && rnd(0, 1) < rate * dt) {
        Particle p{rnd(0, float(width_)), 0, rnd(-2, 2), rnd(6, 11), 20, 0xffffff, 0};
        if (s == Season::Spring) p.c = 0xffb7d0;
        if (s == Season::Autumn) p.c = rnd(0, 1) < .5f ? 0xe08a3c : 0xc9543a;
        if (s == Season::Summer) p = {cx_ + rnd(float(-extL_), float(extR_)), ROOF - rnd(4, 30), rnd(-3, 3), rnd(-2, 2), rnd(3, 6), 0xe8ff7a, 2};
        parts_.push_back(p);
    }
    for (auto& r : rooms_)
        if (r.kind == Kind::Kitchen && slot_ != Slot::Sleep && parts_.size() < 260 && rnd(0, 1) < dt * .8f)
            parts_.push_back({float(cx_ + r.x + r.w - 10), float(ROOF - 13), rnd(1, 2.5f), rnd(-6, -4), 3, 0xd9dde6, 1});
    for (auto& p : parts_) {
        p.x += (p.vx + (p.kind == 0 ? std::sin(t_ + p.y * .2f) * 3 : 0)) * dt;
        p.y += p.vy * dt;
        p.life -= dt;
        bool over = p.x > cx_ - extL_ - 5 && p.x < cx_ + extR_ + 5;
        if (p.kind == 0 && p.y > (over ? ROOF : FLOOR + 1)) p.life = 0;
    }
    parts_.erase(std::remove_if(parts_.begin(), parts_.end(), [](const Particle& p) { return p.life <= 0; }), parts_.end());
}

// ---------------------------------------------------------------- 입력
int Scene::personAt(int x, int y) const {
    for (int i = int(people_.size()) - 1; i >= 0; i--) {
        const auto& p = people_[i];
        if (p.gone) continue;
        float lift = p.y + (p.arrived && p.spot >= 0 ? spots_[p.spot].lift : 0), fy = FLOOR - lift;
        if (std::abs(x - cx_ - p.x) <= 5 && y <= fy && y >= fy - 13) return i;
    }
    return -1;
}
int Scene::catAt(int x, int y) const {
    for (int i = 0; i < int(cats_.size()); i++) {
        const auto& c = cats_[i];
        if (std::abs(x - cx_ - c.x) <= 6 && y <= FLOOR - c.y && y >= FLOOR - c.y - 9) return i;
    }
    return -1;
}
int Scene::plantAt(int x, int y) const {
    for (int i = 0; i < int(plants_.size()); i++)
        if (std::abs(x - cx_ - plants_[i].x) <= 3 && y <= plants_[i].base && y >= plants_[i].base - 9) return i;
    return -1;
}
Hit Scene::hitTest(int x, int y) const {
    if (gift_ && std::abs(x - cx_ - giftX_) <= 7 && y >= giftY_ - 12 && y <= giftY_ + 6) return Hit::Gift;
    if (catAt(x, y) >= 0) return Hit::Cat;
    if (personAt(x, y) >= 0) return Hit::Person;
    if (plantAt(x, y) >= 0) return Hit::Plant;
    int rx = x - cx_;
    if (rx >= -extL_ - 5 && rx < extR_ + 5 && ((y >= ROOF - 1 && y < CEIL) || y >= FLOOR)) return Hit::House;
    if (std::abs(rx) <= 13 && y < ROOF && y >= ROOF - 13 && std::abs(rx) <= y - ROOF + 14) return Hit::House;
    return Hit::None;
}
void Scene::press(int x, int y) {
    auto heart = [&](float px, float py) { parts_.push_back({px, py, 0, -8, 1.2f, 0xff6b81, 3}); };
    switch (hitTest(x, y)) {
        case Hit::Gift:
            for (int i = 0; i < 26; i++)
                parts_.push_back({cx_ + giftX_, giftY_, rnd(-22, 22), rnd(-24, 4), rnd(.5f, 1.4f), Color(i % 2 ? 0xffe27a : 0xff7a8a), 2});
            gift_ = false;
            giftIn_ = rnd(15 * 60, 30 * 60);
            setPoints(points_ + 5);
            break;
        case Hit::Cat: {
            auto& c = cats_[catAt(x, y)];
            c.asleep = false;
            if (c.hop == 0) c.steps.clear();
            c.timer = rnd(3, 6);
            heart(cx_ + c.x, FLOOR - c.y - 14);
            break;
        }
        case Hit::Person: {
            held_ = personAt(x, y);
            auto& p = people_[held_];
            if (p.arrived && p.spot >= 0) p.y = float(spots_[p.spot].lift);
            p.held = true; p.arrived = false; p.spot = -1; p.slack = 0; p.vy = p.alert = 0;
            heart(cx_ + p.x, FLOOR - 18 - p.y);
            break;
        }
        case Hit::Plant: {
            auto& p = plants_[plantAt(x, y)];
            p.wet = 3;
            for (int i = 0; i < 7; i++) parts_.push_back({cx_ + p.x + rnd(-4, 4), p.base - rnd(9, 14), 0, rnd(8, 14), rnd(.4f, .8f), 0x8fd4ff, 2});
            break;
        }
        case Hit::House: {
            shake_ = .5f;
            moving_ = true;  // 누른 채 끌면 집이 따라온다
            grab_ = x - cx_;
            if (y >= FLOOR) break;
            Season s = season();
            Color c = s == Season::Winter ? 0xffffff : s == Season::Spring ? 0xffb7d0 : s == Season::Summer ? 0x8fd06a : 0xe08a3c;
            for (int i = 0; i < 12; i++) parts_.push_back({x + rnd(-14, 14), ROOF - rnd(1, 4), rnd(-6, 6), rnd(-14, -5), rnd(.5f, 1.1f), c, 2});
            break;
        }
        case Hit::None: break;
    }
}
void Scene::drag(int x, int y) {
    if (moving_) { setAnchor(double(x - grab_) / width_); return; }
    if (held_ < 0) return;
    auto& p = people_[held_];
    p.x = std::clamp(float(x - cx_), float(-extL_ - YARD + 6), float(extR_ + YARD - 6));
    p.y = std::clamp(float(FLOOR - y - 6), 0.f, 13.f);  // 천장에 닿지 않게
}
void Scene::release() {
    moving_ = false;
    if (held_ < 0) return;
    auto& p = people_[held_];
    p.held = false;
    p.vy = p.y > 0 ? 0.f : 38.f;  // 제자리 클릭이면 폴짝 뛴다
    p.y = std::max(p.y, .01f);
    p.act = Act::Wander; p.goal = p.x;  // 잠시 두리번거리다 할 일로 돌아간다
    held_ = -1;
}

// ---------------------------------------------------------------- 그리기: 배경
void Scene::drawYard() {
    Season s = season();
    Color top = s == Season::Winter ? 0xf2f7ff : s == Season::Spring ? 0x8fcf6a : s == Season::Summer ? 0x5fae4e : 0xc79a4b;
    Color mid = s == Season::Winter ? 0xc6d7ee : s == Season::Spring ? 0x63a84f : s == Season::Summer ? 0x3f8a43 : 0x9a6f38;
    const int L = cx_ - extL_, R = cx_ + extR_, lo = L - YARD, hi = R + YARD;
    for (int x = lo; x < hi; x++) {
        int edge = std::min(x - lo, hi - 1 - x), cut = edge < 2 ? 3 : edge < 5 ? 1 : 0;
        bool house = x >= L - 3 && x < R + 3;
        unsigned n = hash(x / 3, 5);
        for (int y = FLOOR + cut; y < H; y++) {
            int d = y - FLOOR;
            Color c = d < 2 + int(n % 2) ? top : d < 4 + int(n >> 4) % 2 ? mid : 0x6b4a3a;
            if (house) c = d == 0 ? 0xc99a66 : d == 1 ? 0x8a5f40 : (d == 4 || (x + (d > 4 ? 5 : 0)) % 10 == 0) ? 0x6e6a7a : 0x918c9c;
            static_.put(x, y, c);
        }
        if (!house && s != Season::Winter && hash(x, 77) % 5 == 0) static_.put(x, FLOOR - 1, mid);
        if (!house && s == Season::Spring && hash(x, 78) % 9 == 0) static_.put(x, FLOOR - 1, hash(x) % 2 ? 0xffd34d : 0xff9ec4);
    }
    // 왼쪽: 나무와 고양이 계단, 오른쪽: 우편함과 가로등
    drawPine(static_, L - 19, FLOOR, 22, 3, false);
    for (int i = 0; i < 2; i++) { static_.rect(L - 13 + i * 3, FLOOR - 12 - (1 - i) * 12, 10 - i * 3, 2, 0xa0693f); }
    static_.rect(R + 9, FLOOR - 8, 1, 8, 0x7a5240);
    static_.rect(R + 7, FLOOR - 11, 6, 4, 0xd8383f); static_.rect(R + 7, FLOOR - 9, 6, 1, 0xa52a34); static_.rect(R + 12, FLOOR - 13, 1, 2, 0xffd34d);
    const int x = R + 14, g = FLOOR;
    bool snow = s == Season::Winter;
    static_.rect(x + 3, g - 24, 1, 24, 0x3b3a4a); static_.rect(x + 2, g - 1, 3, 1, 0x3b3a4a);
    static_.rect(x + 1, g - 29, 5, 5, 0x3b3a4a); static_.rect(x + 2, g - 28, 3, 3, 0xe9d9a0);
    static_.rect(x + 2, g - 30, 3, 1, snow ? 0xffffff : 0x3b3a4a);
    if (night()) for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) light(x + 2 + i, g - 28 + j, 0xffe9a0);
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

void Scene::drawRoof() {
    Canvas& c = static_;
    bool snow = season() == Season::Winter;
    const int L = cx_ - extL_ - 5, R = cx_ + extR_ + 5;
    for (auto& r : rooms_) {
        int x = cx_ + r.x, w = r.w, y = ROOF;
        if (r.kind == Kind::Kitchen) {
            c.rect(x + w - 12, y - 10, 5, 10, 0x9a6a5c); c.rect(x + w - 12, y - 6, 5, 1, 0x7c5248);
            c.rect(x + w - 13, y - 12, 7, 2, snow ? 0xffffff : 0x7c5248);
        } else if (r.kind == Kind::Living) {
            c.rect(x + w - 14, y - 12, 1, 12, 0x6d7488); c.rect(x + w - 18, y - 12, 9, 1, 0x6d7488); c.rect(x + w - 17, y - 9, 7, 1, 0x6d7488);
        } else if (r.kind == Kind::Bath) {
            c.rect(x + w - 15, y - 2, 1, 2, 0x5a5f70); c.rect(x + w - 7, y - 2, 1, 2, 0x5a5f70);
            c.rect(x + w - 16, y - 10, 11, 8, 0x5fa0c8); c.rect(x + w - 8, y - 10, 3, 8, 0x4580a8); c.rect(x + w - 16, y - 11, 11, 1, snow ? 0xffffff : 0x8cc4e4);
        } else if (r.kind == Kind::Office && r.x + w / 2 != 0) {  // 실외기
            c.rect(x + w - 16, y - 7, 11, 7, 0xd5d9e2); c.rect(x + w - 14, y - 6, 5, 5, 0x9aa1b2); c.rect(x + w - 12, y - 4, 1, 1, 0x5a5f70);
        }
    }
    // 기준점 위의 박공 다락
    for (int j = 0; j < 13; j++) {
        int hw = 1 + j;
        for (int i = -hw; i <= hw; i++) {
            bool rim = std::abs(i) > hw - 3;
            c.put(cx_ + i, ROOF - 13 + j, rim ? (snow && std::abs(i) > hw - 2 ? 0xffffff : 0xb84c40) : 0xf0dfc2);
        }
    }
    c.rect(cx_ - 3, ROOF - 7, 7, 5, 0x5a3d30);
    for (int j = 0; j < 3; j++) for (int i = -2; i <= 2; i++) if (i) {
        c.put(cx_ + i, ROOF - 6 + j, 0x8fc4dc);
        if (night() && slot_ != Slot::Sleep) light(cx_ + i, ROOF - 6 + j, 0xffd97a);
    }
    for (int x = L; x < R; x++) {
        for (int j = 0; j < CEIL - ROOF; j++) {
            Color col = (j % 3 == 2 || (x + (j / 3) * 2 + 1000) % 5 == 0) ? 0x9c3a36 : 0xc8503f;
            if (j == CEIL - ROOF - 1) col = 0x6b3a36;
            for (auto& r : rooms_) if (r.kind == Kind::Sunroom && x > cx_ + r.x + 2 && x < cx_ + r.x + r.w - 2 && j < 5)
                col = (x - cx_ - r.x) % 8 == 0 ? 0xe8eef4 : (x + j) % 9 == 0 ? 0xe4f6ff : 0x9fd0e4;
            if (snow && j < 1 + int(hash(x / 3, 9) % 3)) col = j ? 0xdfeaf8 : 0xffffff;
            c.put(x, ROOF + j, col);
        }
        if (snow) c.put(x, ROOF - 1, 0xffffff);
    }
    if (holiday()) {
        static const Color bulbs[] = {0xff5d5d, 0xffd34d, 0x63d2ff, 0xff8fd8, 0x9cff7a};
        for (int x = L + 2, i = 0; x < R; x += 6, i++) ornaments_.push_back({x, CEIL + (i % 2), bulbs[i % 5]});
    }
}

void Scene::drawRoom(int index) {
    const Room& r = rooms_[index];
    const int x0 = cx_ + r.x, w = r.w;
    const unsigned s = r.seed;
    Canvas* cv = &static_;
    // x: 방 왼쪽에서, top: 바닥에서 잰 윗변 높이
    auto U = [&](int x, int top, int rw, int rh, Color c) { cv->rect(x0 + x, FLOOR - top, rw, rh, c); };
    auto glow = [&](int x, int top, int rw, int rh, Color c) { for (int j = 0; j < rh; j++) for (int i = 0; i < rw; i++) light(x0 + x + i, FLOOR - top + j, c); };
    auto window = [&](int x, int top, int ww, int wh, int pane) {
        static const Color sky[] = {0xa4dcf4, 0xf6c79a, 0xc48aa6, 0x4b4c86, 0x232a55};
        U(x - 1, top + 1, ww + 2, wh + 2, 0xf4ead8);
        U(x - 2, top - wh, ww + 4, 1, 0xcdb898);
        for (int j = 0; j < wh; j++) for (int i = 0; i < ww; i++) {
            if (i % pane == pane - 1 && i != ww - 1) continue;
            unsigned n = hash(unsigned(x0 - cx_ + x + i + 2000), unsigned(j));
            Color c = sky[nightStep_];
            if (nightStep_ >= 3) { if (n % 71 == 0) c = 0xfff3c0; }
            else if (nightStep_ == 0 && j >= 2 && j <= 3 && (i + s % 7) % 11 < 5 - (j == 2 ? 2 : 0)) c = 0xffffff;
            light(x0 + x + i, FLOOR - top + j, c);
        }
    };
    auto chair = [&](int x, int dir, Color c) {  // 앉은 사람의 x 기준
        U(x - 3, 2, 6, 1, c); U(x - (dir > 0 ? 4 : -3), 9, 1, 8, c); U(x, 1, 1, 1, 0x4a4356);
    };
    static const Color books[] = {0xc8503f, 0x3f77a8, 0xd98a3a, 0x3e8f7c, 0x7a5aa6, 0xe8dcc0};
    auto picture = [&](int x, int top) {
        U(x, top, 9, 7, 0x7a5240); U(x + 1, top - 1, 7, 5, s & 1 ? 0x9fd4ee : 0xf4c890);
        U(x + 1, top - 4, 7, 2, s & 1 ? 0x5aa469 : 0x9a5a7a); U(x + 5, top - 2, 2, 1, 0xfff3c0);
    };

    // 벽지, 걸레받이, 칸막이 벽(아래는 문으로 뚫려 있다)
    static const Color walls[][2] = {{0xdfe6e2, 0xd2dbd8}, {0xf6e6b8, 0xeedaa2}, {0xcfd4ee, 0xc2c8e6}, {0xf2d6bc, 0xeac9ac}, {0xdcecd0, 0xcfe2c2},
                                     {0xd8ecec, 0xc9e0e2}, {0xd9c4a4, 0xcfb894}, {0xe6e0ee, 0xdbd3e6}, {0x584c78, 0x4d426c}, {0xcfeaf0, 0xb4d8e4}};
    auto& wl = walls[int(r.kind)];
    for (int j = 0; j < 30; j++) for (int i = 0; i < w; i++) {
        bool alt = r.kind == Kind::Bath ? (i % 5 == 0 || j % 5 == 0) : r.kind == Kind::Game ? hash(i / 2 + s, j / 2) % 13 == 0 : i % 6 < 2;
        cv->put(x0 + i, CEIL + j, j == 0 ? mul(wl[0], 0xc8c0c8) : alt ? wl[1] : wl[0]);
    }
    U(0, 2, w, 2, mul(wl[0], 0xc0a890));
    U(0, 30, 1, 13, 0x8a6a58); U(w - 1, 30, 1, 13, 0x8a6a58);
    U(0, 18, 2, 1, 0x6b4a3a); U(w - 2, 18, 2, 1, 0x6b4a3a);

    bool on = nightStep_ && lit(r.kind);
    auto lamp = [&](int x) {
        U(x, 30, 1, 3, 0x4a4356); U(x - 2, 27, 5, 1, 0xd98a3a); U(x - 3, 26, 7, 1, 0xd98a3a);
        if (on) glow(x - 2, 25, 5, 1, 0xfff6c0); else U(x - 1, 25, 3, 1, 0xf4e6b8);
    };

    switch (r.kind) {
        case Kind::Office:
            window(23, 27, 15, 8, 8);
            if (r.deco > 0) U(29, 17, 9, 1, 0xa0693f);  // 화분 선반
            for (int d = 0; d < 2; d++) {
                int x = 9 + d * 28;
                chair(x, 1, d ? 0x46608a : 0x8a4a52);
                U(x + 4, 6, 15, 1, 0xc58a55); U(x + 4, 5, 1, 5, 0x7a4c30); U(x + 13, 5, 6, 5, 0xa0693f); U(x + 15, 4, 2, 1, 0xe6c38c);
                U(x + 11, 8, 1, 2, 0x4a4356); U(x + 7, 15, 10, 8, 0x3b3a4a);  // 화면은 drawScreens 에서 그린다
                U(x + 5, 7, 3, 1, 0xd5d9e2);
            }
            if (r.deco > 1) { U(5, 26, 12, 7, 0x7a5240); U(6, 25, 10, 5, 0xe0b47a); U(7, 24, 3, 2, 0xfff3a0); U(11, 24, 3, 3, 0xff9ec4); U(8, 22, 2, 1, 0x9fd4ee); }
            if (r.deco > 2) { U(44, 24, 12, 1, 0xa0693f); for (int i = 0; i < 5; i++) U(45 + i * 2, 28 - int(hash(i, s) % 2), 2, 4, books[(i + s) % 6]); }
            break;
        case Kind::Kitchen:
            U(2, 22, 10, 22, 0xe4eaf0); U(2, 14, 10, 1, 0xa8b2c0); U(10, 19, 1, 4, 0x8a93a4); U(10, 12, 1, 5, 0x8a93a4); U(4, 19, 3, 2, 0xff9ec4);
            U(13, 9, 22, 1, 0xf4ead8); U(13, 8, 22, 8, 0x5a9a8c);
            for (int i = 0; i < 3; i++) { U(13 + i * 7, 8, 1, 8, 0x457a70); U(18 + i * 7, 6, 1, 2, 0xf4ead8); }
            U(27, 8, 8, 8, 0x4a4f60); U(28, 5, 6, 3, 0x2c2f3c); U(28, 12, 6, 3, 0xc8503f); U(27, 12, 8, 1, 0x9c3a36);
            U(13, 27, 13, 7, 0x5a9a8c); U(19, 27, 1, 7, 0x457a70); U(27, 27, 8, 2, 0xa8b2c0); U(29, 30, 4, 3, 0xa8b2c0);
            U(14, 13, 1, 4, 0xe8dcc0); U(16, 12, 2, 3, 0xd98a3a);
            window(42, 27, 13, 9, 7);
            if (r.deco > 1) U(44, 15, 9, 1, 0xa0693f);
            chair(40, 1, 0xa0693f); chair(56, -1, 0xa0693f);
            cv = &front_;
            U(44, 7, 9, 1, 0xd9a066); U(48, 6, 1, 6, 0x7a4c30); U(46, 1, 5, 1, 0x7a4c30); U(45, 8, 2, 1, 0xffffff); U(50, 8, 2, 1, 0xffffff);
            if (r.deco > 0) { U(47, 9, 3, 2, 0xe08a3c); U(48, 10, 2, 1, 0xd8383f); }
            break;
        case Kind::Bedroom: {
            Color quilt = r.bunk ? 0x4a7fc1 : 0xd9709b;
            for (int k = 0; k <= int(r.bunk); k++) {
                int b = k * 13;
                U(3, 10 + b, 2, 10, 0x8a5a3c); U(28, 7 + b, 2, 7, 0x8a5a3c); U(5, 3 + b, 23, 2, 0xa0693f);
                U(5, 5 + b, 23, 2, 0xf4f0ea); U(5, 7 + b, 6, 2, 0xffffff); U(12, 6 + b, 16, 3, quilt); U(12, 6 + b, 2, 3, 0xfdf6ee);
            }
            if (r.bunk) { U(3, 23, 2, 23, 0x8a5a3c); U(28, 20, 2, 20, 0x8a5a3c); U(31, 20, 1, 20, 0x8a5a3c); for (int i = 0; i < 6; i++) U(28, 18 - i * 3, 4, 1, 0xa0693f); }
            else { window(9, 27, 15, 9, 8); U(6, 29, 3, 13, 0xe8a0b8); U(24, 29, 3, 13, 0xe8a0b8); U(6, 29, 21, 1, 0x8a5a3c); }
            U(34, 7, 9, 7, 0xa0693f); U(34, 7, 9, 1, 0xc58a55); U(38, 4, 1, 1, 0xffd34d);
            U(40, 10, 1, 3, 0x4a4356); U(38, 13, 5, 3, 0xffe0a0);
            if (nightStep_ && (on || slot_ == Slot::Sleep)) glow(38, 13, 5, 3, on ? 0xfff0b0 : 0xe0a860);
            if (r.deco > 0) U(35, 15, 9, 1, 0xa0693f);
            if (r.deco > 1) { U(35, 28, 8, 1, 0x7a5240); picture(34, 28); }
            break;
        }
        case Kind::Living:
            window(8, 27, 19, 9, 7);
            U(2, 1, 32, 1, 0x9a5a7a);
            U(5, 12, 26, 9, 0x4f8a9c); U(5, 12, 26, 1, 0x6fb0c0); U(17, 11, 1, 6, 0x3f7284); U(5, 5, 26, 4, 0x5f9cae); U(5, 2, 26, 1, 0x3f7284);
            U(3, 8, 3, 7, 0x3f7284); U(30, 8, 3, 7, 0x3f7284); U(8, 10, 4, 4, 0xf2a33c);
            if (r.deco > 0) picture(34, 28);
            U(49, 6, 18, 5, 0x8a5a3c); U(49, 6, 18, 1, 0xb07a4a); U(57, 5, 1, 4, 0x6b432e); U(57, 8, 2, 2, 0x3b3a4a); U(50, 18, 16, 10, 0x2c2f3c);
            if (r.deco > 2) { U(50, 26, 14, 1, 0xa0693f); for (int i = 0; i < 6; i++) U(51 + i * 2, 30 - int(hash(i, s) % 2), 2, 4, books[(i * 5 + s) % 6]); }
            if (holiday()) { drawPine(static_, x0 + 41, FLOOR, 24, 3, true); }
            else {  // 겨울 축제가 아니면 큰 화분
                U(38, 5, 7, 5, 0xe8dcc0); U(37, 6, 9, 1, 0xf6eeda); U(41, 14, 1, 8, 0x3f7a43);
                for (int i = 0; i < 6; i++) { int lx = 41 + (i % 2 ? 1 : -5), ly = 18 - i * 2 - i % 2; U(lx, ly, 5, 2, i % 3 ? 0x4c9a4a : 0x6cbc5a); }
                U(40, 20, 3, 4, 0x6cbc5a);
            }
            break;
        case Kind::Sunroom:
            window(4, 27, 36, 18, 9);
            U(3, 7, 38, 1, 0xc58a55); U(5, 6, 1, 6, 0x96633a); U(38, 6, 1, 6, 0x96633a); U(21, 6, 1, 6, 0x96633a);
            U(3, 3, 38, 1, 0xa0693f);
            for (int i = 0; i < 3; i++) U(9 + i * 10, 5, 5, 2, i % 2 ? 0x8a6350 : 0xb0523c);
            break;
        case Kind::Pantry:
            U(2, 10, 21, 1, 0xf4ead8); U(2, 9, 21, 9, 0xb07a4a); U(9, 9, 1, 9, 0x8a5a3c); U(16, 9, 1, 9, 0x8a5a3c);
            U(4, 19, 8, 9, 0x4a4356); U(5, 18, 6, 2, 0xd8383f); U(6, 14, 4, 3, 0x2c2836); U(7, 12, 2, 2, 0xffffff); U(14, 12, 2, 2, 0x9fd4ee); U(17, 12, 2, 2, 0xffb7d0);
            U(2, 27, 19, 1, 0xa0693f); for (int i = 0; i < 5; i++) U(3 + i * 4, 29, 2, 2, books[(i + s) % 6]);
            U(29, 24, 11, 24, 0xd8383f); U(29, 24, 1, 24, 0xa52a34); U(30, 22, 7, 14, 0x2c3a50); U(38, 18, 1, 3, 0xffe27a); U(31, 5, 6, 3, 0x5a1a22);
            for (int j = 0; j < 4; j++) for (int i = 0; i < 3; i++) { Color c = books[(i * 2 + j + s) % 6]; U(31 + i * 2, 21 - j * 3, 1, 2, c); if (night()) glow(31 + i * 2, 21 - j * 3, 1, 2, c); }
            break;
        case Kind::Library:
            U(2, 22, 25, 22, 0x7a4c30);
            for (int k = 0; k < 4; k++) {
                U(3, 21 - k * 5, 23, 4, 0x4f2f22);
                for (int i = 0; i < 11; i++) { unsigned n = hash(i + k * 20, s); if (n % 7) U(3 + i * 2 + (i > 5), 21 - k * 5 - int(n >> 4) % 2, 2, 4 - int(n >> 4) % 2, books[(n >> 8) % 6]); }
            }
            U(31, 7, 9, 5, 0x8e6bbf); U(38, 14, 3, 13, 0x73549e); U(31, 2, 1, 2, 0x4a4356); U(39, 1, 1, 1, 0x4a4356); U(30, 8, 2, 3, 0x73549e);
            U(29, 1, 13, 1, 0x3e8f7c);
            if (r.deco > 0) picture(31, 27);
            break;
        case Kind::Meeting:
            U(12, 28, 24, 13, 0x8a93a4); U(13, 27, 22, 11, 0xffffff);
            U(15, 19, 2, 2, 0x4a7fc1); U(18, 21, 2, 4, 0x5aa469); U(21, 23, 2, 6, 0xe0a13a); U(24, 25, 2, 8, 0xd9534f);
            for (int i = 0; i < 3; i++) U(28, 25 - i * 2, 6 - i, 1, 0x9aa1b2);
            window(42, 27, 13, 9, 7);
            chair(11, 1, 0x46608a); chair(49, -1, 0x46608a);
            cv = &front_;
            U(16, 8, 28, 2, 0xc58a55); U(17, 6, 26, 1, 0x96633a); U(19, 5, 2, 5, 0x7a4c30); U(39, 5, 2, 5, 0x7a4c30); U(21, 5, 18, 3, 0xa0693f);
            U(26, 9, 4, 1, 0xffffff); U(34, 10, 2, 2, 0x9fd4ee);
            break;
        case Kind::Game:
            U(3, 23, 10, 23, 0x3f77a8); U(3, 23, 10, 3, 0xffd34d); U(4, 19, 8, 7, 0x1c1a2a); U(3, 11, 11, 2, 0x2d5782); U(5, 12, 1, 1, 0xd8383f); U(8, 12, 1, 1, 0xffe27a);
            if (night()) glow(3, 23, 10, 3, 0xffd34d);
            U(30, 9, 18, 2, 0x3e8f7c); U(30, 9, 18, 1, 0xffffff); U(38, 11, 1, 3, 0xffffff); U(32, 7, 1, 7, 0x3b3a4a); U(45, 7, 1, 7, 0x3b3a4a);
            U(28, 27, 7, 8, 0xff8fd8); U(29, 26, 5, 6, 0x2c2836); U(37, 26, 9, 6, 0x63d2ff); U(38, 25, 7, 4, 0x2c2836);
            if (night()) { glow(28, 27, 7, 1, 0xff8fd8); glow(37, 26, 9, 1, 0x63d2ff); }
            break;
        case Kind::Bath:
            window(9, 27, 11, 7, 6);
            U(27, 25, 8, 9, 0xf4ead8); U(28, 24, 6, 7, 0xd8f0fa); U(29, 23, 1, 3, 0xffffff);
            U(26, 11, 10, 2, 0xffffff); U(30, 9, 2, 9, 0xe4eaf0); U(32, 13, 1, 2, 0x8a93a4);
            U(3, 18, 1, 12, 0x8a93a4); U(3, 18, 4, 1, 0x8a93a4); U(6, 17, 2, 1, 0x8a93a4);
            U(5, 8, 18, 3, 0xa4dcf4);
            cv = &front_;
            U(4, 7, 20, 6, 0xffffff); U(4, 7, 20, 1, 0xe4eaf0); U(6, 2, 16, 1, 0xd3dde8); U(6, 1, 2, 1, 0xffd34d); U(20, 1, 2, 1, 0xffd34d);
            U(18, 9, 3, 2, 0xffd34d); U(20, 10, 2, 2, 0xffd34d); U(22, 9, 1, 1, 0xf08a3a);
            break;
    }
    cv = &static_;
    if (r.kind != Kind::Bedroom && r.kind != Kind::Bath && r.kind != Kind::Library && r.kind != Kind::Game) lamp(r.kind == Kind::Office ? 20 : r.kind == Kind::Kitchen ? 38 : r.kind == Kind::Living ? 46 : r.kind == Kind::Meeting ? 39 : w / 2);
}

void Scene::rebuildStatic() {
    static_.resize(width_, H);
    front_.resize(width_, H);
    lights_.clear();
    ornaments_.clear();
    drawYard();
    const int L = cx_ - extL_, R = cx_ + extR_, wall = CEIL - 1, tall = FLOOR - wall;
    // 바깥벽. 왼쪽 아래에는 고양이 문, 오른쪽에는 열린 현관
    static_.rect(L - 3, wall, 3, tall, 0xe6d2ae); static_.rect(L - 3, wall, 1, tall, 0xb89a78); static_.rect(L - 3, FLOOR - 7, 3, 7, 0x4a3328);
    static_.rect(R, wall, 3, tall - 17, 0xe6d2ae); static_.rect(R + 2, wall, 1, tall - 17, 0xb89a78); static_.rect(R, FLOOR - 18, 4, 1, 0x6b4a3a); static_.rect(R, FLOOR - 17, 1, 17, 0xa0623c);
    drawRoof();
    static_.outline(OUTLINE, 215);
    if (nightStep_) static_.tint(NIGHT[nightStep_]);
    for (int i = 0; i < int(rooms_.size()); i++) {
        drawRoom(i);
        if (!nightStep_) continue;
        Color m = tintAt(rooms_[i].x + 1.f);
        static_.tint(m, cx_ + rooms_[i].x, CEIL, rooms_[i].w, FLOOR - CEIL);
        front_.tint(m, cx_ + rooms_[i].x, CEIL, rooms_[i].w, FLOOR - CEIL);
    }
    for (auto& l : lights_) static_.put(l.x, l.y, l.c);
    dirty_ = false;
}

// ---------------------------------------------------------------- 그리기: 움직이는 것
void Scene::drawScreens(Canvas& out) {
    int f = int(t_ * 4);
    for (int i = 0; i < int(spots_.size()); i++) {
        const Spot& s = spots_[i];
        const Room& r = rooms_[s.room];
        const Person* who = nullptr;
        for (auto& p : people_) if (p.spot == i && p.arrived && !p.held) who = &p;
        if (s.act == Act::Work) {
            int x = cx_ + s.x + 8, y = FLOOR - 14;
            if (!who) { out.rect(x, y, 8, 6, 0x23263a); continue; }
            if (who->slack == 1) {  // 게임
                out.rect(x, y, 8, 6, 0x3a1f5c); out.rect(x, y + 5, 8, 1, 0x7dbb4a);
                int px = f % 8, jump = (f / 2) % 4 == 1 ? 2 : 0;
                out.rect(x + 2, y + 3 - jump, 2, 2, 0xffd34d); out.rect(x + 7 - px, y + 3, 1, 2, 0xff5d5d); out.put(x + (f * 3) % 8, y, 0xffffff);
            } else if (who->slack == 2) {  // 화면 보호기
                out.rect(x, y, 8, 6, 0x10142a); out.rect(x + std::abs(f / 2 % 12 - 6), y + std::abs(f / 2 % 8 - 4), 2, 2, 0x63d2ff);
            } else {  // 올라가는 글줄
                out.rect(x, y, 8, 6, 0x1f3348);
                for (int j = 0; j < 3; j++) { unsigned n = hash(unsigned(j + f / 6), who->seed); out.rect(x + 1 + int(n % 2), y + j * 2, 2 + int((n >> 3) % 4), 1, n % 3 ? 0x9cff9a : 0x7ad0ff); }
            }
        } else if (s.act == Act::Relax && s.x == r.x + 13) {  // 거실 TV: 소파에 누가 있으면 켜진다
            bool on = false;
            for (auto& p : people_) on |= p.arrived && p.act == Act::Relax && p.spot >= 0 && spots_[p.spot].room == s.room;
            int x = cx_ + r.x + 51, y = FLOOR - 17;
            out.rect(x, y, 14, 8, 0x23263a);
            if (on) {
                int sc = (f / 24) % 3;
                static const Color bg[] = {0x7ac0e8, 0xf0a060, 0x5a4a90}, fg[] = {0x5aa469, 0x8a4a52, 0x2c2836};
                out.rect(x, y, 14, 5, bg[sc]); out.rect(x, y + 5, 14, 3, fg[sc]);
                out.rect(x + 2 + (f / 2) % 9, y + 3, 2, 3, 0xffffff);
            }
        } else if (s.act == Act::Play && s.x == r.x + 17) {
            int x = cx_ + r.x + 5, y = FLOOR - 18;
            out.rect(x, y, 6, 5, who ? 0x14284a : 0x1c1a2a);
            if (who) { out.rect(x + (f % 4), y, 2, 1, 0xff5d5d); out.rect(x + 2 + (f / 2) % 3, y + 4, 2, 1, 0x9cff7a); out.put(x + 3, y + 3 - f % 3, 0xffffff); }
            else if (f / 4 % 2) out.rect(x + 1, y + 2, 4, 1, 0xffe27a);
        } else if (s.act == Act::Play && s.x == r.x + 26 && who) {  // 탁구공: 두 명이면 오간다
            const Person* other = nullptr;
            for (auto& p : people_) if (p.spot == i + 1 && p.arrived && !p.held) other = &p;
            float k = other ? std::fmod(t_ * 1.3f, 2.f) : 0, u = k > 1 ? 2 - k : k;
            out.rect(int(cx_ + r.x + 31 + u * 15), other ? int(FLOOR - 11 - 6 * std::abs(std::sin(u * 6.283f))) : FLOOR - 10 - f % 4, 1, 1, 0xffffff);
        }
    }
}

void Scene::drawPlant(Canvas& out, const Plant& p) {
    static const Color pots[] = {0xc8623c, 0xe8dcc0, 0x5f9cae, 0xd98a3a}, blooms[] = {0xff7a9c, 0xffd34d, 0xb58cff, 0xff9a52, 0xffffff};
    const Color tone = p.base < ROOF ? NIGHT[nightStep_] : tintAt(float(p.x));
    const int x = cx_ + p.x, y = p.base, st = stage(p), sway = p.wet > 0 ? int(t_ * 5) % 2 : 0;
    auto R = [&](int dx, int up, int w, int h, Color c) { out.rect(x + dx, y - up + 1, w, h, mul(c, tone)); };
    const Color pot = pots[(p.seed >> 4) % 4], leaf = 0x4c9a4a, pale = 0x7cc860, bloom = blooms[(p.seed >> 12) % 5];
    const int kind = int((p.seed >> 16) % 4), top = 3;
    if (kind == 0) {  // 꽃대
        int h = 1 + st;
        R(0, top + h, 1, h, leaf);
        if (st > 0) R(-1, top + 1 + st / 2, 1, 1, pale);
        if (st > 1) R(1, top + 2, 1, 1, pale);
        if (st == 3) R(sway, top + h + 1, 1, 1, bloom);
        if (st == 4) { R(-1 + sway, top + h + 2, 3, 3, bloom); R(sway, top + h + 1, 1, 1, 0xfff3c0); }
    } else if (kind == 1) {  // 선인장
        int h = 2 + st;
        R(-1, top + h, 3, h, leaf); R(0, top + h, 1, h, pale);
        if (st > 1) { R(2, top + 3, 1, 1, leaf); R(3, top + 4, 1, 2, leaf); }
        if (st > 2) { R(-2, top + 4, 1, 1, leaf); R(-3, top + 5, 1, 2, leaf); }
        if (st == 4) R(-1, top + h + 1, 2, 1, bloom);
    } else if (kind == 2) {  // 둥근 덤불
        int r = 1 + st / 2;
        R(-r, top + r + 1, 2 * r + 1, r + 1, leaf); R(-r + 1 + sway, top + r + 2, 2 * r - 1, 1, pale);
        if (st > 1) { R(-r - 1, top + 1, 1, 2, pale); R(r + 1, top + 2, 1, 3, leaf); }
        if (st == 4) { R(-2, top + 3, 1, 1, bloom); R(1, top + 2, 1, 1, bloom); R(0, top + 5, 1, 1, bloom); }
    } else {  // 뾰족한 잎
        for (int i = -1; i <= 1; i++) { int h = 1 + st - std::abs(i); if (h > 0) { R(i * (1 + st / 3), top + h, 1, h, i ? leaf : pale); } }
        if (st > 2) { R(-3 + sway, top + 3, 1, 1, pale); R(3 - sway, top + 3, 1, 1, pale); }
        if (st == 4) R(0, top + 6, 1, 1, bloom);
    }
    R(-2, 3, 5, 1, mul(pot, 0xffffff)); R(-1, 2, 3, 2, mul(pot, 0xd8d0d0));
}

void Scene::drawPerson(Canvas& out, const Person& p) {
    static const Color coats[] = {0xd9534f, 0x4a7fc1, 0x5aa469, 0xe0a13a, 0x8e6bbf, 0x3fa3a3, 0xd9709b};
    static const Color hair[] = {0x4a3328, 0x8a5a34, 0x2a2430, 0xc98a45, 0xb9b3ae};
    static const Color skin[] = {0xf6cfae, 0xe5b48c, 0xb97f58, 0x8c5a3e};
    const unsigned s = p.seed;
    const Color coat = coats[s % 7], sk = skin[(s >> 5) % 4], hr = hair[(s >> 9) % 5];
    const bool atSpot = p.arrived && p.spot >= 0 && !p.held && p.y <= 0;
    const Pose pose = atSpot ? spots_[p.spot].pose : Pose::Stand;
    const int lift = atSpot ? spots_[p.spot].lift : 0, beat = int(t_ * 5 + s % 7);
    const int sx = cx_ + int(std::lround(p.x));
    const Color tone = tintAt(p.x);

    if (pose == Pose::Lie) {  // 이불 밖으로 머리만 나온다
        int y = FLOOR - 9 - lift, breath = int(t_ * .8f + s % 5) % 2;
        auto R = [&](int x, int yy, int w, int h, Color c) { out.rect(sx + x, y + yy, w, h, mul(c, tone)); };
        R(-3, -1, 5, 4, sk); R(-4, -1, 2, 4, hr); R(-3, -2, 5, 1, hr); R(0, 1, 2, 1, 0x5a3d30);
        R(3, 0 - breath, 13, 3 + breath, mul(coat, 0xf0f0f0)); R(3, 0 - breath, 2, 3 + breath, 0xfdf6ee);
        return;
    }
    tmp_.resize(15, 18);
    auto R = [&](int x, int y, int w, int h, Color c) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) tmp_.put(p.dir > 0 ? x + i + 1 : 13 - x - i, y + j + 1, c); };
    const bool walking = !p.arrived && !p.held && p.y <= 0 && p.alert <= 0;
    const int step = p.held ? int(t_ * 10) % 2 : walking ? int(p.phase) % 2 : 0;
    const bool nap = atSpot && p.slack == 2, sit = pose == Pose::Sit;
    const int bob = sit || pose == Pose::Tub ? 1 : walking && step ? 1 : 0, hx = nap ? 2 : 0, hy = bob + (nap ? 2 : 0);
    const Color pants = 0x3a3346;
    if (pose != Pose::Tub) {
        if (sit) { R(4, 12, 6, 2, pants); R(8, 14, 2, 2, pants); }
        else { R(4, 13, 2, step ? 2 : 3, pants); R(7, 13, 2, walking && !step ? 2 : 3, pants); }
        R(4, 8 + bob, 5, 5 - bob, coat);
        if (!sit) R(4, 12, 5, 1, pants);
        if (p.held || p.alert > 0) { R(3, 6, 1, 3, coat); R(9, 6, 1, 3, coat); }
        else if (atSpot && p.act == Act::Work && !nap) { R(6, 9, 1, 2, mul(coat, 0xb0b0b0)); R(7, 10 - beat % 2 * (p.slack ? 0 : 1), 4, 1, sk); }
        else if (atSpot && p.act == Act::Coffee) { R(6, 9, 3, 1, mul(coat, 0xb0b0b0)); int up = beat / 6 % 3 == 0 ? 2 : 0; R(9, 9 - up, 2, 2, 0xffffff); }
        else if (atSpot && p.act == Act::Read) { R(7, 9 + bob, 1, 2, sk); R(8, 8 + bob, 3, 3, 0xd8383f); R(9, 8 + bob, 1, 3, 0xffffff); }
        else if (atSpot && p.act == Act::Water) { R(7, 9, 2, 1, sk); R(9, 8, 3, 3, 0x5fa0c8); R(12, 7, 1, 1, 0x5fa0c8); }
        else if (atSpot && p.act == Act::Eat) { int up = beat / 3 % 3 == 0 ? 2 : 0; R(7, 10 - up, 3, 1, sk); R(10, 9 - up, 1, 1, 0xd5d9e2); }
        else if (atSpot && (p.act == Act::Cook || p.act == Act::Play)) R(7, 9 - beat % 2, 4, 1, sk);
        else R(6, 9 + bob, 1, 3, mul(coat, 0xa0a0a0));
        if (!p.resident && !p.held && (walking || p.alert > 0) && (p.act == Act::Out || !inHouse(p.x))) { R(7, 11, 4, 3, 0x7a4c30); R(8, 10, 2, 1, 0x4a2c1c); }
    }
    R(4 + hx, 4 + hy, 5, 4, sk);
    if (nap) R(7 + hx, 6 + hy, 2, 1, 0x7a4a3a); else R(7 + hx, 5 + hy, 1, 1, 0x241c2e);
    R(4 + hx, 3 + hy, 5, 1, hr); R(4 + hx, 4 + hy, 1, 3, hr);
    if (s >> 13 & 1) R(3 + hx, 4 + hy, 1, 5, hr);  // 긴 머리
    if (pose == Pose::Tub) { R(4, 2 + hy, 5, 2, 0xffffff); }
    else if (holiday() && s % 3 != 2) {
        R(4 + hx, 2 + hy, 5, 2, 0xd8383f); R(5 + hx, 1 + hy, 3, 1, 0xd8383f); R(4 + hx, 3 + hy, 5, 1, 0xffffff); R(3 + hx, 1 + hy, 2, 1, 0xffffff);
    } else if (season() == Season::Winter && !inHouse(p.x)) {
        R(4, 2 + bob, 5, 2, coats[(s >> 3) % 7]); R(4, 8 + bob, 5, 1, coats[(s >> 3) % 7]);
    }
    tmp_.outline(OUTLINE, 230);
    if (nightStep_) tmp_.tint(tone);
    out.blit(tmp_, sx - 7, int(std::lround(FLOOR - p.y)) - 17 - lift);
}

// 머리 위 말풍선: 졸음, 들킴, 하고 있는 일
void Scene::drawBubble(Canvas& out, const Person& p) {
    if (p.gone || p.held) return;
    bool atSpot = p.arrived && p.spot >= 0;
    int lift = atSpot ? spots_[p.spot].lift : 0, x = cx_ + int(std::lround(p.x)), y = FLOOR - 16 - lift;
    if (atSpot && (p.act == Act::Sleep || p.slack == 2)) {
        if (p.act == Act::Sleep) y += 6;
        for (int k = 0; k < 2; k++) {
            float u = std::fmod(t_ * .35f + k * .5f + float(p.seed % 10) / 10, 1.f);
            int zx = x + 3 + int(u * 4), zy = y - 1 - int(u * 7), a = int((1 - u) * 255);
            out.rect(zx, zy, 3, 1, 0xffffff, a); out.put(zx + 1, zy + 1, 0xffffff, a); out.rect(zx, zy + 2, 3, 1, 0xffffff, a);
        }
        return;
    }
    bool show = p.alert > 0 || (atSpot && std::fmod(t_ + float(p.seed % 23), 23.f) < 4);
    if (!show) return;
    int bx = x - 4, by = y - 9;
    out.rect(bx + 1, by - 1, 7, 9, OUTLINE); out.rect(bx - 1, by + 1, 11, 5, OUTLINE); out.rect(bx, by, 9, 7, OUTLINE);
    out.rect(bx + 1, by, 7, 7, 0xffffff); out.rect(bx, by + 1, 9, 5, 0xffffff); out.put(x, by + 7, 0xffffff);
    auto R = [&](int dx, int dy, int w, int h, Color c) { out.rect(bx + dx, by + dy, w, h, c); };
    if (p.alert > 0) { R(4, 1, 1, 3, 0xe04848); R(4, 5, 1, 1, 0xe04848); return; }
    if (p.slack == 1 || p.act == Act::Play) { R(2, 2, 5, 3, 0x5a4a90); R(1, 3, 1, 2, 0x5a4a90); R(7, 3, 1, 2, 0x5a4a90); R(3, 3, 1, 1, 0xffffff); R(5, 3, 1, 1, 0xff5d5d); return; }
    switch (p.act) {
        case Act::Coffee: R(2, 2, 4, 4, 0x8a5a3c); R(6, 3, 1, 2, 0x8a5a3c); R(3, 1, 1, 1, 0xb9b3ae); break;
        case Act::Eat: case Act::Cook: R(2, 3, 5, 2, 0xe08a3c); R(1, 5, 7, 1, 0x9aa1b2); R(3, 1, 1, 1, 0xb9b3ae); R(5, 1, 1, 1, 0xb9b3ae); break;
        case Act::Read: R(1, 2, 3, 3, 0x4a7fc1); R(5, 2, 3, 3, 0x4a7fc1); R(4, 3, 1, 3, 0x2d5782); break;
        case Act::Water: R(4, 1, 1, 1, 0x4aa8e0); R(3, 2, 3, 3, 0x4aa8e0); break;
        case Act::Relax: case Act::Bathe: R(3, 1, 1, 4, 0x8e6bbf); R(4, 1, 3, 1, 0x8e6bbf); R(6, 1, 1, 3, 0x8e6bbf); R(2, 4, 2, 2, 0x8e6bbf); R(5, 3, 2, 2, 0x8e6bbf); break;
        default: for (int i = 0; i < 3; i++) R(2 + i * 2, 3, 1, 1, int(t_ * 3) % 3 >= i ? 0x3a3346 : 0xb9b3ae);
    }
}

void Scene::drawCat(Canvas& out, const Cat& c) {
    static const Color fur[] = {0xf0a04a, 0x5a5468}, mark[] = {0xc9742c, 0xf4f0ea};
    const Color a = fur[c.seed % 2], b = mark[c.seed % 2];
    tmp_.resize(15, 12);
    auto R = [&](int x, int y, int w, int h, Color col) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) tmp_.put(c.dir > 0 ? x + i + 1 : 13 - x - i, y + j + 1, col); };
    const int f = int(c.phase) % 2, tail = int(t_ * 1.5f + c.seed) % 2;
    if (!c.steps.empty()) {  // 걷거나 뛰는 중
        bool hop = c.steps.front().hop && c.hop > 0;
        R(3, 5, 7, 3, a); R(5, 5, 1, 2, b); R(7, 5, 1, 2, b);
        R(2, 2 + f, 1, 4 - f, a); R(1, 2 + f, 1, 1, b);
        R(9, 2, 4, 4, a); R(9, 1, 1, 1, a); R(12, 1, 1, 1, a); R(11, 3, 1, 1, 0x241c2e); R(12, 4, 1, 1, 0xffb7c0);
        if (hop) { R(2, 8, 2, 1, a); R(10, 7, 2, 1, a); }
        else { R(3 + f, 8, 1, 2, a); R(5 - f, 8, 1, 2, a); R(8 + f, 8, 1, 2, a); R(9 - f + 1, 8, 1, 2, a); }
    } else if (c.asleep) {  // 몸을 말고 잔다
        int up = int(t_ * .8f) % 2;
        R(3, 6 - up, 7, 4 + up, a); R(2, 7, 9, 3, a); R(4, 6 - up, 1, 2, b); R(6, 6 - up, 1, 2, b);
        R(8, 6, 4, 4, a); R(8, 5, 1, 1, a); R(11, 5, 1, 1, a); R(9, 8, 2, 1, b); R(2, 9, 6, 1, b);
    } else {  // 앉아 있다
        R(5, 5, 4, 5, a); R(4, 7, 5, 3, a); R(8, 6, 1, 4, b);
        R(6, 1, 5, 4, a); R(6, 0, 1, 1, a); R(10, 0, 1, 1, a);
        bool blink = std::fmod(t_ + c.seed, 5.f) < .2f;
        if (!blink) { R(7, 2, 1, 1, 0x241c2e); R(9, 2, 1, 1, 0x241c2e); }
        R(8, 3, 1, 1, 0xffb7c0); R(2, 9, 2, 1, a); R(1, 8 - tail, 1, 1 + tail, b);
    }
    tmp_.outline(OUTLINE, 230);
    bool roof = c.y >= FLOOR - ROOF - 1;
    if (nightStep_) tmp_.tint(roof ? NIGHT[nightStep_] : tintAt(c.x));
    int x = cx_ + int(std::lround(c.x)), y = FLOOR - int(std::lround(c.y));
    out.blit(tmp_, x - 7, y - 11);
    if (c.asleep && c.steps.empty()) {
        float u = std::fmod(t_ * .3f, 1.f);
        int zx = x + 5 + int(u * 3), zy = y - 11 - int(u * 5), al = int((1 - u) * 220);
        out.rect(zx, zy, 3, 1, 0xffffff, al); out.put(zx + 1, zy + 1, 0xffffff, al); out.rect(zx, zy + 2, 3, 1, 0xffffff, al);
    }
}

void Scene::render(Canvas& out) {
    if (dirty_) rebuildStatic();
    if (out.w != width_ || out.h != H) out.resize(width_, H);
    out.px = static_.px;

    for (size_t i = 0; i < ornaments_.size(); i++) {
        auto& o = ornaments_[i];
        bool on = (int(t_ * (shake_ > 0 ? 9 : 1.6f)) + int(i)) % 3 != 0;
        out.put(o.x, o.y, o.c, on ? 255 : 110);
        if (on) for (int d = 0; d < 4; d++) out.put(o.x + (d == 0) - (d == 1), o.y + (d == 2) - (d == 3), o.c, night() ? 90 : 45);
    }
    if (night()) {  // 가로등 불빛
        int lx = cx_ + extR_ + 17, ly = FLOOR - 27;
        for (int j = -8; j <= 8; j++) for (int i = -8; i <= 8; i++)
            if (i * i + j * j < 64) out.put(lx + i, ly + j, 0xffdc82, 64 - i * i - j * j);
    }
    drawScreens(out);
    for (auto& p : plants_) drawPlant(out, p);
    for (auto& p : people_) if (!p.gone && p.arrived && !p.held) drawPerson(out, p);
    out.blit(front_, 0, 0);
    for (auto& p : people_) if (!p.gone && (!p.arrived || p.held)) drawPerson(out, p);
    for (auto& c : cats_) drawCat(out, c);
    for (auto& p : people_) drawBubble(out, p);

    if (gift_) {
        int x = cx_ + int(giftX_), y = int(giftY_);
        if (giftY_ < ROOF - 6) {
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
