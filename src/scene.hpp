// 플랫폼 독립적인 긴 집 시뮬레이션 + 픽셀 렌더러.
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
    void tint(Color mul) { tint(mul, 0, 0, w, h); }
    void tint(Color mul, int x, int y, int rw, int rh);  // 밤 색조
    void outline(Color c, int a);  // 어떤 배경화면에서도 보이도록 외곽선 추가
};

// weekday: 0 일요일 ~ 6 토요일. day: 식물이 자라는 기준이 되는 날짜 번호(하루에 1씩 증가)
struct Clock { int month = 12, hour = 12, minute = 0, weekday = 4, day = 0; };

enum class Season { Spring, Summer, Autumn, Winter };
enum class Kind { Office, Kitchen, Bedroom, Living, Sunroom, Pantry, Library, Meeting, Game, Bath };
enum class Slot { Sleep, Morning, Work, Lunch, Evening };
enum class Act { Work, Meet, Eat, Cook, Coffee, Sleep, Relax, Play, Read, Water, Bathe, Wander, Out };
enum class Pose { Stand, Sit, Lie, Tub };
enum class Hit { None, House, Person, Cat, Plant, Gift };

// 아래 구조체의 x 는 모두 집의 기준점(cx_)에서 잰 거리다. 집을 옮기면 전부 함께 움직인다.
struct Room { Kind kind; int x, w; unsigned seed; int deco; bool bunk; };  // deco: 0~3, 켜 둘수록 늘어나는 소품
struct Spot { Act act; Pose pose; int x, dir, lift, room; };  // 한 사람이 쓰는 자리
struct Plant { int x, base; unsigned seed; float wet; };      // base: 화분 바닥의 화면 y

struct Person {
    float x = 0, y = 0, vy = 0;  // y: 바닥 위 높이
    float goal = 0, timer = 0, phase = 0, alert = 0;
    int dir = 1, spot = -1, slack = 0;  // slack: 0 일함 1 게임 2 낮잠
    Act act = Act::Wander;
    Slot slot = Slot::Sleep;
    bool resident = false, arrived = false, gone = false, held = false, run = false;
    unsigned seed = 0;
};

struct Cat {
    struct Step { bool hop; float x, y; };
    float x = 0, y = 0, timer = 0, phase = 0, hop = 0, x0 = 0, y0 = 0;
    int dir = 1;
    bool asleep = false;
    unsigned seed = 0;
    std::vector<Step> steps;
};

struct Particle { float x, y, vx, vy, life; Color c; int kind; };  // 0 낙하물 1 연기 2 반짝임 3 하트

class Scene {
public:
    static constexpr int H = 84;      // 논리 픽셀 높이
    static constexpr int FLOOR = 77;  // 방 바닥선
    static constexpr int CEIL = 47;   // 방 천장선
    static constexpr int ROOF = 41;   // 지붕 윗면
    static constexpr int YARD = 26;   // 집 양옆 마당 폭
    static constexpr float AWAY = 180;  // 입력이 이만큼(초) 없으면 자리를 비운 것으로 본다

    explicit Scene(unsigned seed = 1);
    void setWidth(int w);
    void setClock(const Clock& c);
    void setIdle(float seconds);  // 마지막 입력 뒤 지난 시간. 입력 내용은 받지 않는다
    void setWorkStart(int hour);  // 출근 시각. 퇴근은 9시간 뒤
    int workStart() const { return workStart_; }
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

    // 집 위치: 화면 폭에 대한 기준점의 비율(0 왼쪽 ~ 1 오른쪽). 지붕을 끌면 바뀐다.
    double anchor() const { return anchor_; }
    void setAnchor(double a);

private:
    float rnd(float a, float b);
    int personAt(int x, int y) const;
    int catAt(int x, int y) const;
    int plantAt(int x, int y) const;
    Season season() const;
    bool holiday() const { return clock_.month == 12; }
    bool night() const { return nightStep_ >= 2; }
    bool weekend() const { return clock_.weekday == 0 || clock_.weekday == 6; }
    Slot slotAt(int minutes) const;
    Slot slotOf(const Person& p) const;
    bool lit(Kind k) const;
    Color tintAt(float x) const;
    bool inHouse(float x) const { return x > -extL_ && x < extR_; }
    int stage(const Plant& p) const;

    void relayout();
    void furnish(int room);
    void place();
    void settle();
    void think(Person& p, bool toDesk = false);
    void arrive(Person& p);
    void updatePerson(Person& p, float dt);
    void planCat(Cat& c);
    void updateCat(Cat& c, float dt);

    void rebuildStatic();
    void drawYard();
    void drawRoom(int index);
    void drawRoof();
    void drawPine(Canvas& c, int cx, int base, int height, unsigned seed, bool main);
    void drawScreens(Canvas& out);
    void drawPlant(Canvas& out, const Plant& p);
    void drawPerson(Canvas& out, const Person& p);
    void drawBubble(Canvas& out, const Person& p);
    void drawCat(Canvas& out, const Cat& c);
    void light(int x, int y, Color c) { lights_.push_back({x, y, c}); }

    struct Light { int x, y; Color c; };

    std::mt19937 rng_;
    Canvas static_, front_, tmp_;  // front_: 앉은 사람을 가리는 식탁, 욕조 등
    std::vector<Light> lights_, ornaments_;
    std::vector<Room> rooms_;
    std::vector<Spot> spots_;
    std::vector<Light> perches_;  // 고양이가 올라가는 곳 (x, 바닥 위 높이)
    std::vector<Plant> plants_;
    std::vector<Person> people_;
    std::vector<Cat> cats_;
    std::vector<Particle> parts_;
    Clock clock_;
    Slot slot_ = Slot::Work;
    int width_ = 960, cx_ = 480, level_ = 0, nightStep_ = 0, held_ = -1, workStart_ = 9;
    unsigned litMask_ = 0;
    double points_ = 0;
    float t_ = 0, shake_ = 0, giftIn_ = 90, giftX_ = 0, giftY_ = -1;
    bool gift_ = false, dirty_ = true, moving_ = false, settled_ = false, away_ = false;
    double anchor_ = .5;
    int extL_ = 30, extR_ = 30, grab_ = 0;  // 기준점에서 집 양 끝까지의 거리
};
