#pragma once
#include <string>

// 배포 채널 URL. 태그 릴리스를 만드는 CI가 저장소 주소를 자동으로 넣는다.
// 예: https://github.com/OWNER/REPO/releases/latest/download
// 비어 있으면 업데이트 기능은 꺼진다.
#ifndef UPDATE_BASE_URL
#define UPDATE_BASE_URL ""
#endif
#ifndef APP_VERSION
#define APP_VERSION "0.0.0"
#endif

namespace updater {

enum class Result { UpToDate, Installed, Disabled, NetworkError, BadManifest, HashMismatch, WriteError };

struct Outcome {
    Result result = Result::Disabled;
    std::string version;
};

// 새 버전이 있으면 내려받아 SHA-256을 확인하고 현재 exe를 교체한다(블로킹, 작업 스레드용).
// Installed 가 돌아오면 restart() 후 프로세스를 종료하면 된다.
Outcome checkAndInstall();
bool restart();       // 실패하면 이전 exe로 되돌린다
void cleanupOld();    // 이전 업데이트가 남긴 *.old 삭제
bool newer(const std::string& a, const std::string& b);  // a > b

}  // namespace updater
