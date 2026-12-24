# 나무마을 (Namuville)

Windows 작업표시줄 바로 위에 사는 픽셀 마을입니다. 켜 두면 나무가 자라고 건물과 주민이 늘어납니다.
C++17 / Win32만 사용하며 exe 하나로 실행됩니다.

## 조작

| 동작 | 결과 |
|---|---|
| 나무 클릭 | 눈, 꽃잎, 낙엽이 떨어짐 |
| 나무 드래그 | 마을을 좌우로 이동 (메뉴의 "마을을 가운데로"로 복귀) |
| 주민 클릭 / 드래그 | 폴짝 뜀 / 들어서 옮김 |
| 선물 클릭 | 성장 +5분 |
| 나무, 주민, 트레이 아이콘 우클릭 | 메뉴 |
| 트레이 아이콘 더블클릭 | 숨기기 / 보이기 |

그 외 영역의 클릭은 뒤쪽 창으로 통과합니다. 전체 화면 앱이 켜지면 자동으로 숨습니다.
저장 파일은 `%LOCALAPPDATA%\Namuville\save.ini` 이고 업데이트해도 유지됩니다.

## 자동 업데이트 켜기

1. GitHub에 **공개** 저장소를 만들고 이 폴더를 push 합니다. (비공개 저장소의 릴리스는 앱이 받을 수 없습니다.)
2. 버전 태그를 push 합니다.

       git tag v0.1.0
       git push origin v0.1.0

3. Actions가 빌드해서 Release에 `Namuville.exe`와 `latest.txt`를 올립니다. **이 Release의 exe를 설치하세요.**
   저장소 주소는 빌드할 때 자동으로 들어갑니다. 직접 빌드한 exe에는 주소가 없어 업데이트가 꺼져 있습니다.

이후에는 코드를 고치고 `v0.2.0`처럼 더 높은 태그만 push하면 됩니다.
앱은 시작 5초 뒤와 6시간마다 새 버전을 확인하고, SHA-256이 맞을 때만 교체한 뒤 다시 시작합니다.

SHA-256은 다운로드 손상을 막는 용도입니다. exe와 해시가 같은 저장소에 있으므로 저장소 계정이 탈취되면 막지 못합니다.
GitHub 2단계 인증을 켜고, 널리 배포할 때는 코드 서명을 추가하세요. 서명이 없으면 SmartScreen 경고가 뜰 수 있습니다.

## 빌드

Linux / WSL:

    sudo apt install g++-mingw-w64-x86-64 cmake
    cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
    cmake --build build

Visual Studio 2022용 설정도 CMake에 있지만 아직 확인하지 않았습니다: `cmake -B build -A x64`

## 고칠 곳

| 파일 | 내용 |
|---|---|
| `src/scene.cpp` | 그림, 건물, 주민, 계절. 건물 순서는 `PLAN`, 성장 속도는 `Scene::need` |
| `src/main.cpp` | 창, 트레이 메뉴, 저장 |
| `src/updater.cpp` | 업데이트 확인과 exe 교체 |
| `tools/preview.cpp` | 창 없이 장면을 이미지로 저장 |

새 건물은 `Kind`에 추가하고 `widthOf`, `drawBuilding`, `PLAN`에 넣으면 됩니다.

    g++ -std=c++17 tools/preview.cpp src/scene.cpp -o preview
    ./preview out.pam 960 900 12 21    # 폭, 점수(분), 월, 시
