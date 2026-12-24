// 플랫폼 독립적인 마을 시뮬레이션 + 픽셀 렌더러.
// Win32 헤더를 쓰지 않으므로 Linux에서도 tools/preview.cpp 로 그림을 확인할 수 있다.
#pragma once
#include <cstdint>
#include <random>
#include <vector>

using Color = uint32_t;  // 0xRRGGBB

struct Canvas {
    int w = 0, h = 0;
    std::vector<uint32_t> px;  // premultiplied ARGB (UpdateLayeredWindow 형식)

    void resize(int W, int H) { w = W; h = H; px.assign(size_t(W) * H, 0); }
    void clear() { std::fill(px.begin(), px.end(), 0u); }
    void put(int x, int y, Color c, int a = 255);
    void rect(int x, int y, int rw, int rh, Color c, int a = 255);
    void blit(const Canvas& s, int dx, int dy);
    void tint(Color mul);       // 밤 색조
    void outline(Color c, int a);  // 어떤 배경화면에서도 보이도록 외곽선 추가
};

struct Clock { int month = 12, day = 24, hour = 12, minute = 0; };

enum class Season { Spring, Summer, Autumn, Winter };
enum class Kind { House, Lantern, Pine, Well, Bakery, Snowman, Bench, Market, Windmill, Campfire, Tower, Fence };
enum class Hit { None, Tree, Villager, Gift };

struct Building { Kind kind; int x, w; unsigned seed; int rel; };  // rel: 나무 기준 위치

struct Villager {
    float x = 0, y = 0, vy = 0;  // y: 지면 위 높이
    int dir = 1;
    float timer = 0, phase = 0;
    bool walking = false, held = false;
    unsigned seed = 0;
};

struct Particle { float x, y, vx, vy, life; Color c; int kind; };  // 0 낙하물 1 연기 2 반짝임 3 하트

class Scene {
public:
    static constexpr int H = 84;       // 논리 픽셀 높이
    static constexpr int GROUND = 77;  // 건물 바닥선

    explicit Scene(unsigned seed = 1);
    void setWidth(int w);
    void setClock(const Clock& c);
    void update(float dt);
    void render(Canvas& out);

    // 성장 점수: 켜 둔 시간 1분 = 1점, 선물 1개 = 5점
    double points() const { return points_; }
    void setPoints(double p);
    int level() const { return level_; }
    double nextNeed() const { return need(level_); }
    static double need(int index);

    Hit hitTest(int x, int y) const;
    void press(int x, int y);
    void drag(int x, int y);
    void release();
    bool dragging() const { return held_ >= 0 || moving_; }

    // 마을 위치: 화면 폭에 대한 나무의 비율(0 왼쪽 ~ 1 오른쪽). 나무를 끌면 바뀐다.
    double anchor() const { return anchor_; }
    void setAnchor(double a);

private:
    float rnd(float a, float b);
    int villagerAt(int x, int y) const;
    int treeHeight() const;
    Season season() const;
    bool holiday() const { return clock_.month == 12; }
    bool night() const { return nightStep_ >= 2; }
    void relayout();
    void place();
    void rebuildStatic();
    void drawGround();
    void drawBuilding(const Building& b);
    void drawPine(Canvas& c, int cx, int base, int height, unsigned seed, bool main);
    void drawVillager(Canvas& out, const Villager& v);
    void light(int x, int y, Color c) { lights_.push_back({x, y, c}); }

    struct Light { int x, y; Color c; };

    std::mt19937 rng_;
    Canvas static_, tmp_;
    std::vector<Light> lights_, ornaments_;
    std::vector<Building> buildings_;
    std::vector<Villager> villagers_;
    std::vector<Particle> parts_;
    Clock clock_;
    int width_ = 960, cx_ = 480, level_ = 0, nightStep_ = 0, held_ = -1;
    double points_ = 0;
    float t_ = 0, shake_ = 0, giftIn_ = 90, giftX_ = 0, giftY_ = -1;
    bool gift_ = false, dirty_ = true, moving_ = false;
    double anchor_ = .5;
    int extL_ = 30, extR_ = 30, grab_ = 0;  // 나무에서 마을 양 끝까지의 거리
};
