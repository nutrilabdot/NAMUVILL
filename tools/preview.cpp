// 창 없이 장면만 PAM(RGBA) 이미지로 저장하는 개발용 도구.
// 사용법: preview out.pam 폭 점수 월 시 [경과초] [분] [요일 0~6] [자리비움초] [날짜번호] [복귀 뒤 초]
#include <cstdio>
#include <cstdlib>

#include "../src/scene.hpp"

int main(int c, char** v) {
    if (c < 6) return std::fprintf(stderr, "preview out.pam width points month hour [seconds] [minute] [weekday] [idle] [day] [back]\n"), 1;
    auto arg = [&](int i, double d) { return c > i ? std::atof(v[i]) : d; };
    Scene s(5);
    s.setWidth(std::atoi(v[2]));
    s.setClock({std::atoi(v[4]), std::atoi(v[5]), int(arg(7, 20)), int(arg(8, 4)), int(arg(10, 7))});
    s.setIdle(float(arg(9, 0)));
    s.setPoints(std::atof(v[3]));
    Canvas out;
    for (int i = 0, n = int(arg(6, 20) * 10); i < n; i++) s.update(.1f);
    if (c > 11) {  // 자리를 비웠다가 돌아온 직후
        s.setIdle(0);
        for (int i = 0, n = int(arg(11, 0) * 10); i < n; i++) s.update(.1f);
    }
    s.render(out);
    FILE* f = std::fopen(v[1], "wb");
    if (!f) return 1;
    std::fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", out.w, out.h);
    for (uint32_t p : out.px) {
        int a = p >> 24;
        auto un = [&](int q) { return a ? q * 255 / a : 0; };
        std::fputc(un((p >> 16) & 255), f); std::fputc(un((p >> 8) & 255), f); std::fputc(un(p & 255), f); std::fputc(a, f);
    }
    std::fclose(f);
}
