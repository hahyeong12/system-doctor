# System Doctor

WSL2 Ubuntu에서 Windows 11의 CPU, RAM, 저장공간을 진단하는 C 기반 UNIX 프로그래밍 텀프로젝트입니다. 진단 근거를 한국어로 안내하고, 사용자가 승인한 작업의 결과와 두 번의 상태 측정값을 비교합니다.

## 빌드와 실행

WSL2 Ubuntu의 GCC, `make`와 Windows PowerShell 5.1 interop가 필요합니다. Ubuntu의 `build-essential` 패키지에 GCC와 `make`가 포함되어 있습니다.

```sh
cd /home/hahyeong/system-doctor
command -v powershell.exe
make
./system-doctor
```

| 메뉴 | 동작 |
|---|---|
| 0. 종료 | 프로그램 종료 |
| 1. 내 PC 종합 진단 | 새로 측정하고 문제 의심 여부, 수치, 먼저 확인할 항목을 표시 |
| 2. CPU·메모리 상세 분석 | CPU·RAM 게이지와 각각 최대 10개 프로세스 표시 |
| 3. 저장공간 및 정리 후보 분석 | 로컬 드라이브 상태 표시. `D`를 선택하면 기본 다운로드 폴더를 읽기 전용으로 검사 |
| 4. 문제 원인과 해결 방법 | 자원별 판단 근거와 사용자가 취할 수 있는 조치 안내 |
| 5. 개선 작업 실행 | Windows 도구 열기, 파일 휴지통 이동, 정상 창 닫기, 전용 테스트와 시작 항목 조회 |
| 6. 개선 전후 비교 | 최근 승인 작업 직전 또는 이전 측정과 비교하도록 새로 측정 |
| 7. 결과 보고서 저장 | 최근 진단, 작업과 전후 비교를 UTF-8 텍스트로 저장 |

`./system-doctor --once`는 전체 진단과 상세 목록을 한 번 출력합니다. Windows RAM과 프로세스 목록, CPU 3개 구간을 읽으면 0을 반환합니다. 필수 수집 실패는 1, 잘못된 인수는 2입니다. `./system-doctor --scan-downloads`는 다운로드 폴더만 읽습니다. `NO_COLOR=1 ./system-doctor`는 ASCII 막대를 사용합니다.

## 자원별 진단

| 자원 | 기준과 측정 |
|---|---|
| CPU | 약 1초 간격의 연속 세 구간에서 유휴 시간과 전체 시간의 증가량을 비교합니다. 논리 프로세서가 64개 이하이면 Windows `GetSystemTimes`를 우선 사용하고, 그 외에는 Windows 전체 WMI 카운터를 사용합니다. 유효하지 않은 표본이 있으면 최대 여섯 구간 안에서 다시 시도합니다. 세 구간 모두 85% 이상이면 지속 고부하, 일부만 넘으면 일부 상승입니다. 개별 프로세스의 CPU는 같은 PID와 시작 시각에서 수집한 CPU 시간 증가량을 실제 경과 시간과 Windows 논리 프로세서 수로 나눈 전체 처리 능력 대비 평균입니다. |
| RAM | Windows가 인식한 총 물리 메모리와 현재 사용 가능량을 사용합니다. 사용률 90% 이상 또는 사용 가능 RAM 1 GiB 미만이면 압박 가능성을 표시합니다. 작업 집합은 프로세스가 RAM에 올린 페이지로 공유 데이터가 중복될 수 있습니다. 사용 가능 RAM이 반복해서 낮을 때는 지원 여부를 확인한 후 확장을 검토할 수 있습니다. |
| 저장공간 | Windows CIM의 로컬 고정 드라이브 총량과 남은 용량을 사용합니다. 남은 공간이 5 GiB 미만이거나 전체의 10% 미만이면 확인을 권합니다. |

짧은 자원 측정만으로 체감 속도의 모든 원인을 판단할 수 없습니다. 지표 수집 실패는 측정 불가로 표시합니다. [Microsoft의 GetSystemTimes](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getsystemtimes) · [WMI CPU 원시 카운터 계산 방식](https://learn.microsoft.com/en-us/windows/win32/wmisdk/monitoring-performance-data)

## 개선 작업과 제한

- **5 → A / B**는 Windows 시작 프로그램 설정 또는 작업 관리자에 열기 요청을 보냅니다. 작업 관리자 안내에는 최근 진단의 상위 항목 이름과 PID가 표시됩니다.
- **5 → C**는 `TEST`가 입력되면 이 작업이 생성한 대기용 PowerShell 자식만 종료하는 Phase 3 시연입니다.
- **3 → D, 5 → D**의 스캔은 NTFS 로컬 기본 다운로드 폴더의 바로 아래만 대상으로 합니다. 최대 1,500개 또는 약 2.5초의 열거 범위에서 미디어·PDF 최대 15개를 크기순으로 표시합니다. 시간 한도는 열거 항목 사이에서 확인하며 PowerShell 시작과 Windows API 대기 시간은 별도입니다. OneDrive, 리디렉션, 재분석 지점, 숨김·시스템 파일과 여러 하드 링크를 가진 파일은 제외합니다. 긴 경로 등 Windows에서 처리에 실패하는 항목은 건너뜁니다.
- 파일 하나를 고르면 실제 경로·크기·UTC 수정 시각을 확인할 수 있습니다. `RECYCLE` 입력 뒤에도 정규화 경로, 파일 속성, 볼륨/파일 ID, 생성·수정 시각과 크기를 확인합니다. Windows Shell에 휴지통 전용 요청을 보내고, 사전 콜백이 휴지통으로 요청되었는지와 파일 식별을 다시 확인합니다. 사후 콜백의 휴지통 항목과 원래 경로 부재를 확인해야 성공으로 표시합니다. 휴지통 이동이 막히면 실패로 표시합니다. 빈 입력은 취소입니다. Shell의 경로 기반 작업에는 마지막 확인과 실행 사이에 짧은 시간 간격이 있으므로 동기화·이름 변경이 진행 중인 파일에는 사용하지 마세요. 휴지통 이동으로 여유 공간이 즉시 늘어난다고 보장할 수 없습니다. [Windows Shell IFileOperation 플래그](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ifileoperation-setoperationflags)
- **5 → E**는 Chrome, Edge, VS Code, Firefox에 한해 현재 사용자 세션, 알려진 설치 경로, 공급자 서명, PID, 시작 시각과 주 창을 검증합니다. `CLOSE`를 입력하면 `CloseMainWindow`를 호출합니다. 최대 3초 뒤 종료 확인과 요청만 보낸 상태를 구분합니다. 설치 방식이 다르거나 권한·서명·창을 확인할 수 없는 경우 거부합니다. 앱의 저장 확인창은 직접 처리하세요. [Microsoft의 CloseMainWindow 설명](https://learn.microsoft.com/en-us/dotnet/api/system.diagnostics.process.closemainwindow)
- **5 → F**는 현재 사용자 시작 폴더와 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`의 등록 이름을 읽습니다. 활성 상태와 변경은 Windows 설정에서 확인합니다. 자동 비활성화·복원은 지원하지 않습니다. 시작 항목 변경 효과는 다음 로그인에 나타날 수 있습니다.

## 전후 비교와 보고서

조치를 승인하면 RAM·CPU·저장공간을 새로 측정하고 작업 직전 값으로 기억합니다. 메뉴 6은 새로 측정해 이전·이후·변화량을 한 행에 표시하며, 조치 없이도 최근 측정과 비교할 수 있습니다. 지표가 누락되거나 RAM 용량·드라이브 식별자가 달라진 경우는 비교 불가로 표시합니다. 변화량에는 동시에 실행된 다른 작업의 영향도 들어갑니다.

메뉴 7은 실행 디렉터리의 `reports/`에 UTF-8 보고서를 생성합니다. 디렉터리와 파일의 생성 모드는 각각 `0700`, `0600`입니다. 파일명 충돌 시 숫자 접미사를 바꾸고, 심볼릭 링크인 보고서 디렉터리나 다른 사용자에게 열린 디렉터리를 거부합니다. 계정 이름, 실행 경로, 파일 이름, 프로세스 이름·PID를 보고서에 저장하지 않습니다. 보고서와 로그는 Git에서 제외됩니다.

## 모듈과 UNIX 시스템 콜

| 모듈 | 책임 |
|---|---|
| `runner.c` | `fork()`, `execvp()`로 PowerShell 실행. `pipe()`, `dup2()`, `poll()`, `read()`로 출력과 오류를 함께 수집하고 `waitpid()`로 종료 확인. 정리 대상 데이터는 임시 입력 스트림으로 보내 PowerShell 코드와 분리 |
| `collector.c`, `snapshot.c`, `diagnosis.c` | Windows 수집 명령, 프로토콜 파싱, 자원별 기준과 프로세스 분류 |
| `storage.c`, `windows/storage.ps1` | 제한된 후보 스캔, 파일 식별 확인, Windows Shell 휴지통 작업 |
| `actions.c`, `windows/close_app.ps1` | Windows 도구, 시작 항목 조회, 앱 정상 종료 요청과 전용 테스트 |
| `main.c`, `report.c`, `comparison.c`, `report_file.c` | 메뉴·비교·출력. 보고서에서 `mkdir()`, `open()`, `fstat()`, `openat()`, `write()`, `close()`로 디렉터리 검증과 파일 쓰기 |

## 테스트와 발표

```sh
make
make test
make test-live
# 아래 두 명령은 전용 파일과 창을 실제로 만들므로 명시적으로 선택
make test-recycle-live
make test-close-live
```

`make test`는 모의 PowerShell로 진단, 파일 스캔, 취소, 성공·실패 응답, 비교, 보고서 보호 및 40열 UTF-8/ASCII 출력을 검증합니다. `make test-live`는 실제 Windows 자원 수집과 읽기 전용 스캔을 검증합니다. 두 전용 대상 시험은 직접 생성한 파일과 창에서만 실행되며, 다른 파일 ID 또는 다른 시작 시각은 거부되는지도 확인합니다.

발표용 데스크톱이나 노트북에서는 넓은 터미널에서 `1 → 2 → 3 → D`로 요약, 게이지, 저장공간을 먼저 보여주세요. 사진을 찍을 때는 실제 파일 목록에 개인정보가 들어갈 수 있으므로 테스트 목록 또는 보고서 화면을 사용하세요. 조치 시연은 전용 더미 시험으로 보여줄 수 있습니다. 메뉴 조치 흐름을 보여주려면 테스트용 사본을 준비하고 `3 → D → 5 → D`에서 Enter 취소를 먼저 보여준 뒤 다시 선택해 `RECYCLE`을 승인합니다. 이어서 `6 → 7`로 비교와 보고서를 보여주세요.
