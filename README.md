# System Doctor

WSL2 Ubuntu에서 Windows 11 호스트의 RAM과 CPU 사용량을 읽고, 한국어로 상태와 개선 방법을 안내하는 C 기반 UNIX 프로그래밍 텀프로젝트입니다.

## 빌드와 실행

Ubuntu의 `build-essential` 패키지에 GCC와 `make`가 포함되어 있습니다. WSL에서 Windows PowerShell 5.1의 `powershell.exe`를 실행할 수 있어야 합니다.

```sh
cd /home/hahyeong/system-doctor
command -v powershell.exe
make
./system-doctor
```

| 메뉴 | 동작 |
|---|---|
| 1. PC 전체 상태 진단 | 새로 수집한 RAM, CPU, 프로세스 순위와 권장 사항 표시 |
| 2. 메모리 사용량 분석 | 최근 측정의 RAM과 메모리 상위 프로세스 표시 |
| 3. CPU 사용량 분석 | 최근 측정의 CPU 구간별 사용률과 CPU 상위 프로세스 표시 |
| 4. 문제 원인 및 개선 권장 사항 | 최근 측정이 판정 기준에 해당하는지 설명하고 필요한 경우 조치 안내 |
| 5. 재진단 | 다시 수집해서 전체 결과 표시 |
| 6. 종료 | 프로그램 종료. 이전 버전의 `0`도 사용 가능 |

최근 결과가 없으면 메뉴 2–4에서도 한 번 수집합니다. `./system-doctor --once`는 메뉴 없이 전체 진단을 한 번 실행합니다. Windows RAM, 프로세스 목록과 전체 CPU 3개 구간을 수집하면 종료 코드 0을 반환합니다. 실행 또는 주요 수집 실패는 1, 잘못된 인수는 2입니다. 개별 프로세스의 CPU는 일부만 측정될 수 있습니다.

## 측정 방식

- **Windows RAM**은 `Win32_OperatingSystem.TotalVisibleMemorySize`와 `Win32_PerfFormattedData_PerfOS_Memory.AvailableKBytes`로 조회합니다. 전체 용량은 하드웨어 예약 영역 등을 제외하고 Windows가 인식한 물리 메모리입니다. 전체에서 사용 가능량을 빼서 사용량을 추정합니다.
- **전체 CPU**는 `Win32_PerfRawData_PerfOS_Processor`의 `_Total` 원시 카운터를 약 1초 간격으로 네 번 읽어 세 구간을 계산합니다. 각 구간의 사용률은 `(1 - 유휴 카운터 증가량 / 카운터 경과 시간) × 100`입니다. 화면의 평균은 유효 구간 사용률의 산술 평균입니다. [Microsoft의 WMI 원시 카운터 계산 방식](https://learn.microsoft.com/en-us/windows/win32/wmisdk/monitoring-performance-data)
- **프로세스 CPU**는 `Get-Process`의 두 측정에서 PID와 시작 시각이 모두 같은 항목을 비교합니다. `TotalProcessorTime`의 증가량을 `Stopwatch`의 실제 경과 시간과 Windows 논리 프로세서 수의 곱으로 나눈 뒤 100을 곱합니다. 따라서 전체 처리 능력 대비 구간 평균 비율입니다. 측정 중 새로 시작했거나 읽을 권한이 없는 프로세스의 CPU는 측정 불가입니다.
- **순위**는 메모리와 CPU 각각 최대 10개입니다. 동률은 PID 오름차순입니다. 작업 집합은 프로세스가 RAM에 올려 둔 데이터의 크기입니다. 공유 데이터가 중복될 수 있으므로 작업 집합을 합산해 회수 가능량을 추정하지 않습니다. 알려진 이름에는 프로그램 종류를 표시합니다.

## 진단 기준

임계값은 [include/diagnosis.h](include/diagnosis.h)에 정의됩니다.

| 자원 | 판단 기준 |
|---|---|
| RAM | 사용률이 90% 이상이거나 사용 가능량이 1 GiB 미만이면 압박 가능성 표시 |
| CPU | 세 구간 모두 85% 이상이면 측정 중 높은 부하가 이어진 것으로 표시 |
| CPU 일부 상승 | 세 구간 중 일부만 85% 이상이면 일부 구간 상승으로 표시 |
| 측정 누락 | RAM 수집에 실패하거나 CPU 유효 구간이 3개 미만이면 해당 자원의 상태 판단을 보류 |

이 기준은 짧은 측정 결과를 해석하는 데 사용합니다. 프로그램을 먼저 살펴볼 순서는 각 자원 사용량을 기준으로 안내합니다. 사용자 대신 프로세스를 종료하거나 파일 및 시스템 설정을 변경하는 기능은 구현 범위 밖입니다.

## UNIX 시스템 콜

| 호출 | 역할 |
|---|---|
| `pipe()` | 표준 출력과 표준 오류를 전달할 파이프 두 개를 생성 |
| `fork()` | Windows PowerShell을 실행할 WSL 자식 프로세스를 생성 |
| `dup2()` | 자식의 출력과 오류를 파이프에 연결하고 자식 입력을 `/dev/null`에 연결해 메뉴 입력을 보호 |
| `execvp()` | 셸을 거치지 않고 `PATH`에서 Windows PowerShell을 실행 |
| `poll()`, `read()` | 준비된 두 파이프를 번갈아 읽어 한쪽 파이프가 가득 차는 문제를 방지 |
| `waitpid()` | 자식을 회수하고 종료 코드나 시그널 종료를 확인 |

## 테스트

```sh
make test
make test-live
```

`make test`는 프로토콜 파싱, UTF-8 이름, 파이프 수집, 상위 순위, 재진단과 메뉴 이동을 검증합니다. 모의 PowerShell로 정상 상태, RAM 부족, CPU 고부하, 구간 일부 상승, 수집 실패도 검증합니다. `make test-live`는 실제 Windows에서 RAM, 전체 CPU 3개 구간, 논리 프로세서 수, 두 프로세스 순위의 범위와 정렬을 확인합니다. 테스트 결과에는 실제 프로세스 이름과 PID를 출력하지 않습니다.

제한된 샌드박스에서 WSL의 Windows 연동 소켓이 차단되면 Windows 프로그램 실행이 허용된 WSL Ubuntu 터미널에서 `make test-live`를 실행하세요.
