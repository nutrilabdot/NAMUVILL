# res/app.ico 를 만드는 도구: python tools/make_icon.py (Pillow 필요)
# 작은 크기에서도 고양이 얼굴이 보이도록 16, 24, 32 칸 그림을 따로 그리고 나머지는 정수배로 키운다.
import os
import sys

from PIL import Image

OUT, ROOF, ROOF2, WALL, WALL2 = "#241c2e", "#d9534a", "#a83c3c", "#f8e6b8", "#e6c890"
CAT, CAT2, PINK, WOOD, LIGHT = "#f0a04a", "#c9742c", "#ff9eb0", "#8a5a3c", "#ffd34d"
WHITE, GREEN, POT = "#ffffff", "#5cb050", "#b0523c"


def canvas(n):
    im = Image.new("RGBA", (n, n))

    def r(x, y, w, h, c):
        im.paste(c, (x, y, x + w, y + h))
    return im, r


def gable(r, n, top, rows, step, edge):
    """가운데가 뾰족한 지붕. step: 한 줄 내려갈 때 한쪽이 넓어지는 칸 수"""
    for j in range(rows):
        half = min(n // 2, 1 + int(j * step))
        r(n // 2 - half, top + j, half * 2, 1, OUT)
        if half > edge:
            r(n // 2 - half + edge, top + j, (half - edge) * 2, 1, ROOF2 if j % 3 == 2 else ROOF)


def icon16():
    im, r = canvas(16)
    r(2, 7, 12, 9, OUT)
    r(3, 7, 10, 8, WALL)
    gable(r, 16, 0, 8, 1, 1)
    r(0, 7, 16, 1, OUT)
    # 고양이 얼굴
    r(4, 8, 1, 1, CAT); r(11, 8, 1, 1, CAT); r(4, 9, 3, 1, CAT); r(9, 9, 3, 1, CAT)
    r(4, 10, 8, 5, CAT)
    r(7, 10, 2, 1, CAT2)
    r(5, 11, 1, 2, OUT); r(10, 11, 1, 2, OUT)
    r(7, 13, 2, 1, PINK)
    return im


def icon24():
    im, r = canvas(24)
    r(16, 1, 5, 8, OUT); r(17, 2, 3, 7, WOOD)
    r(2, 10, 20, 14, OUT); r(3, 11, 18, 12, WALL); r(3, 11, 18, 1, WALL2)
    gable(r, 24, 0, 11, 1.1, 1)
    r(0, 10, 24, 1, OUT)
    # 고양이
    r(5, 12, 5, 3, OUT); r(14, 12, 5, 3, OUT); r(5, 14, 14, 9, OUT)
    r(6, 13, 2, 3, CAT); r(16, 13, 2, 3, CAT); r(8, 14, 1, 1, CAT); r(15, 14, 1, 1, CAT)
    r(6, 15, 12, 8, CAT)
    r(9, 15, 1, 2, CAT2); r(11, 15, 2, 3, CAT2); r(14, 15, 1, 2, CAT2)
    r(8, 18, 2, 2, OUT); r(14, 18, 2, 2, OUT)
    r(8, 18, 1, 1, WHITE); r(14, 18, 1, 1, WHITE)
    r(11, 20, 2, 1, PINK)
    r(2, 23, 20, 1, OUT)
    return im


def icon32():
    im, r = canvas(32)
    r(22, 2, 6, 10, OUT); r(23, 3, 4, 9, WOOD); r(22, 5, 6, 1, OUT)
    r(3, 14, 26, 18, OUT); r(4, 15, 24, 16, WALL); r(4, 15, 24, 1, WALL2)
    gable(r, 32, 0, 15, 1.05, 1)
    r(0, 14, 32, 1, OUT)
    r(13, 7, 6, 5, OUT); r(14, 8, 4, 3, LIGHT)  # 다락 창
    r(4, 30, 24, 1, WOOD)
    # 고양이: 얼굴, 몸, 꼬리
    r(8, 16, 5, 4, OUT); r(19, 16, 5, 4, OUT); r(8, 19, 16, 9, OUT); r(10, 27, 12, 4, OUT)
    r(9, 17, 2, 3, CAT); r(11, 18, 1, 2, CAT); r(21, 17, 2, 3, CAT); r(20, 18, 1, 2, CAT)
    r(9, 20, 14, 7, CAT); r(11, 27, 10, 4, CAT)
    r(10, 18, 1, 1, PINK); r(21, 18, 1, 1, PINK)
    r(12, 20, 1, 2, CAT2); r(15, 20, 2, 3, CAT2); r(19, 20, 1, 2, CAT2)
    r(11, 22, 2, 3, OUT); r(19, 22, 2, 3, OUT); r(11, 22, 1, 1, WHITE); r(19, 22, 1, 1, WHITE)
    r(14, 24, 4, 3, WHITE); r(15, 24, 2, 1, PINK); r(15, 26, 2, 1, OUT)
    r(13, 28, 2, 3, WHITE); r(17, 28, 2, 3, WHITE); r(15, 28, 2, 3, CAT2)
    # 화분
    r(24, 27, 4, 1, POT); r(25, 28, 2, 3, POT); r(25, 23, 1, 4, GREEN); r(24, 24, 1, 2, GREEN); r(26, 22, 1, 3, GREEN); r(27, 24, 1, 2, GREEN)
    return im


if __name__ == "__main__":
    a, b, c = icon16(), icon24(), icon32()
    up = lambda im, k: im.resize((im.width * k, im.height * k), Image.NEAREST)
    images = [a, b, c, up(b, 2), up(c, 2), up(c, 4), up(c, 8)]
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "res", "app.ico")
    images[-1].save(path, sizes=[i.size for i in images], append_images=images[:-1])
