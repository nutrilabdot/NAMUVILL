// 창 없이 장면만 PAM(RGBA) 이미지로 저장하는 개발용 도구.
// 사용법: preview out.pam 폭 점수 월 시 [경과초]
#include <cstdio>
#include <cstdlib>

#include "../src/scene.hpp"

int main(int c, char** v) {
    if (c < 6) return std::fprintf(stderr, "preview out.pam width points month hour [seconds]\n"), 1;
    Scene s(5);
    s.setWidth(std::atoi(v[2]));
    s.setClock({std::atoi(v[4]), 24, std::atoi(v[5]), 20});
    s.setPoints(std::atof(v[3]));
    Canvas out;
    for (int i = 0, n = int((c > 6 ? std::atof(v[6]) : 20) * 10); i < n; i++) s.update(.1f);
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
