# 나무마을 (Namuville)

Windows 작업표시줄 바로 위에 놓이는 픽셀 단면 집입니다. 사람들이 나와 같은 시간에 일하고 쉬며,
고양이가 지붕과 가구 위를 오가고, 화분이 실제 날짜에 맞춰 자랍니다.
C++17 / Win32만 사용하며 exe 하나로 실행됩니다.

![평일 오전, 자리 비움, 밤](docs/preview.png)

## 집의 하루

| 시간 (9시 출근 기준) | 하는 일 |
|---|---|
| 7시 ~ 9시 | 집에 사는 사람이 일어나 아침을 먹고, 다른 직원이 밖에서 출근 |
| 9시 ~ 18시 | 업무, 회의, 커피. 12시부터 1시간은 점심 |
| 18시 ~ 23시 | 직원은 퇴근하고 사는 사람은 TV, 게임, 독서, 목욕 |
| 23시 이후 | 불을 끄고 잠 |

- 사람마다 0~11분 일찍 출근하고 늦게 퇴근합니다. 출근 시각은 메뉴의 "근무 시간"에서 6~11시로 바꿉니다.
- 토요일과 일요일은 쉽니다. 공휴일은 구분하지 않습니다.
- **자리 비움**: 근무 시간에 키보드와 마우스 입력이 3분 동안 없으면 게임을 하거나 낮잠을 자며 딴짓합니다.
  돌아오면 깜짝 놀라 자리로 뛰어갑니다. Windows가 알려 주는 마지막 입력 시각(`GetLastInputInfo`)만 쓰며,
  무엇을 입력했는지는 읽거나 저장하지 않습니다.
- 켜 두면 방, 소품, 사람이 늘어납니다. 화면 폭이 차면 방은 더 늘지 않습니다.

## 조작

| 동작 | 결과 |
|---|---|
| 지붕이나 바닥 드래그 | 집을 좌우로 이동 (메뉴의 "집을 가운데로"로 복귀) |
| 사람 클릭 / 드래그 | 폴짝 뜀 / 들어서 옮김 |
| 고양이 클릭 | 쓰다듬기 |
| 화분 클릭 | 물 주기 |
| 선물 클릭 | 성장 +5분 |
| 집의 위 항목이나 트레이 아이콘 우클릭 | 메뉴 |
| 트레이 아이콘 더블클릭 | 숨기기 / 보이기 |

그 외 영역(방 안의 빈 곳 포함)의 클릭은 뒤쪽 창으로 통과합니다. 전체 화면 앱이 켜지면 자동으로 숨습니다.
저장 파일은 `%LOCALAPPDATA%\Namuville\save.ini` 이고 업데이트해도 유지됩니다. 0.1.0의 성장 점수도 이어집니다.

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

## Steam에 올리기

Steam은 파일을 직접 업데이트하므로 Steam판은 자체 업데이트 코드와 메뉴를 뺀 별도 빌드입니다.

    cmake -B build-steam -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DSTEAM_BUILD=ON -DAPP_VERSION=0.1.0
    cmake --build build-steam

`UPDATE_BASE_URL`을 함께 지정하면 설정 단계에서 오류가 납니다. GitHub Release의 exe는 스스로 교체되므로 Steam에 올리지 마세요.

**비용:** 앱 하나당 100 USD(또는 현지 통화 상당액)입니다. 환불되지 않지만, 조정 총매출이 1,000 USD 이상이 되면 이후 정산 때 돌려받습니다. Steam 지갑으로는 낼 수 없습니다. ([등록비](https://partner.steamgames.com/doc/gettingstarted/appfee) 문서 기준. 결제 전에 금액을 다시 확인하세요.)

**순서** ([가입 절차](https://partner.steamgames.com/doc/gettingstarted/onboarding), [출시 절차](https://partner.steamgames.com/doc/store/releasing))

1. [Steamworks](https://partner.steamgames.com/steamdirect)에 가입해 계약서에 서명하고 등록비를 냅니다.
2. 은행, 세금, 신원 정보를 제출합니다. 세금 정보 확인에 영업일 2~7일이 걸릴 수 있습니다.
3. 앱의 App ID와 Depot ID를 확인하고, 실행 옵션을 `Namuville.exe`로 지정합니다.
4. 아래 방법으로 빌드를 올리고 Steamworks에서 기본 브랜치에 적용합니다.
5. 상점 페이지와 빌드를 차례로 검토받습니다. 상점 페이지는 공개하려는 날보다 영업일 7일 이상 먼저 제출하는 것이 좋습니다.
6. 상점 페이지를 "출시 예정"으로 2주 이상 공개한 뒤 출시합니다. 처음 몇 개의 앱은 등록비를 낸 날부터 30일도 지나야 합니다.

Steam은 주로 게임을 받고 게임이 아닌 소프트웨어는 일부 분야만 받습니다. 결제 전에 [등록 가능한 콘텐츠](https://partner.steamgames.com/steamdirect)를 확인하세요.

**업로드** ([SteamPipe 문서](https://partner.steamgames.com/doc/sdk/uploading)): Steamworks SDK의 `tools\ContentBuilder`에서 합니다.

1. `build-steam/Namuville.exe`를 `content` 폴더에 넣습니다.
2. `steam/app_build.vdf.example`을 `scripts\app_build.vdf`로 복사하고 App ID와 Depot ID를 채웁니다.
3. `builder` 폴더에서 실행합니다. 예시는 `Preview`가 `1`이라 검사만 합니다. 결과가 맞으면 `0`으로 바꿔 다시 실행하세요.

       steamcmd.exe +login <빌드 계정> +run_app_build ..\scripts\app_build.vdf +quit

업로드 전용 계정을 따로 만들고, 비밀번호나 로그인 토큰은 저장소에 넣지 마세요.

## 고칠 곳

| 파일 | 내용 |
|---|---|
| `src/scene.cpp` | 그림, 방, 사람, 고양이, 화분. 방 순서는 `PLAN`, 하루 일과는 `slotAt`, 행동 비율은 `think`, 성장 속도는 `Scene::need` |
| `src/main.cpp` | 창, 트레이 메뉴, 저장 |
| `src/updater.cpp` | 업데이트 확인과 exe 교체 |
| `tools/preview.cpp` | 창 없이 장면을 이미지로 저장 |

새 방은 `Kind`에 추가하고 `widthOf`, `furnish`(자리), `drawRoom`(그림), `PLAN`에 넣으면 됩니다.

    g++ -std=c++17 tools/preview.cpp src/scene.cpp -o preview
    ./preview out.pam 960 900 12 21              # 폭, 점수(분), 월, 시
    ./preview out.pam 960 900 12 15 60 0 4 600   # 이어서 경과 초, 분, 요일(0=일), 자리 비움 초
