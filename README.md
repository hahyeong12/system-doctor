# System Doctor

Windows 11 호스트의 물리 RAM과 프로세스 작업 집합을 WSL2 Ubuntu에서 조회하는 C 기반 UNIX 프로그래밍 텀프로젝트입니다.

## 빌드와 실행

WSL2 Ubuntu에서 C 컴파일러와 `make`를 준비합니다. Ubuntu의 `build-essential` 패키지에 둘 다 포함되어 있습니다. Windows PowerShell 5.1의 `powershell.exe`를 WSL에서 실행할 수 있어야 합니다.

```sh
cd /home/hahyeong/system-doctor
command -v powershell.exe
make
./system-doctor
```

메뉴에서 `1`을 선택할 때마다 Windows 데이터를 새로 가져옵니다. `0`을 입력하거나 입력을 끝내면 종료합니다. 메뉴 없이 한 번 실행하려면 `./system-doctor --once`를 사용합니다. 이 모드는 RAM과 프로세스 수집에 모두 성공하면 0, 한쪽 이상 실패하면 1을 반환합니다.

## 수집 및 판정 기준

- 전체 RAM은 Windows의 `Win32_OperatingSystem.TotalVisibleMemorySize`입니다. 하드웨어 예약 영역 등을 제외하고 Windows가 인식한 물리 메모리를 GiB로 표시합니다.
- 사용 가능 RAM은 Windows 성능 카운터의 `Win32_PerfFormattedData_PerfOS_Memory.AvailableKBytes`입니다. 전체에서 사용 가능량을 뺀 값으로 사용량을 추정합니다.
- `Get-Process`가 제공하는 PID, 이름, 작업 집합(`WorkingSet64`)을 수집합니다. 작업 집합 기준 내림차순으로 최대 10개를 표시하고, 동률은 PID 오름차순으로 정렬합니다. 공유 페이지는 여러 작업 집합에 포함될 수 있습니다. 수집 중 종료되거나 조회할 수 없는 프로세스가 누락될 수 있습니다.
- 사용률이 90% 이상이거나 사용 가능 RAM이 1 GiB 미만이면 메모리 압박 가능성을 표시합니다. 한 번 수집한 값에 적용하는 Phase 1 휴리스틱입니다. 사용자가 종료해도 된다고 확인한 앱이나 탭을 직접 닫도록 안내합니다.
- RAM과 프로세스 모두 Windows에서 읽습니다. Windows 조회에 실패하면 실패 항목을 표시합니다. 프로그램은 정보 조회와 안내만 수행합니다.

WSL 부모 프로세스는 `pipe()`로 표준 출력과 오류 수집용 파이프를 만들고 `fork()`로 자식을 생성합니다. 자식은 `dup2()`로 두 스트림을 연결하고 `execvp()`로 Windows PowerShell을 실행합니다. 부모는 `poll()`과 `read()`로 두 스트림을 수집하고 `waitpid()`로 종료 상태를 확인합니다.

## 테스트

```sh
make test
make test-live
```

`make test`는 프로토콜 파싱, 오류 처리, UTF-8 이름, 정렬, 파이프 수집, 메뉴 재진단과 상위 10개 출력을 검증합니다. 메뉴 테스트에는 모의 PowerShell을 사용합니다. `make test-live`는 실제 Windows에서 RAM과 프로세스를 가져와 RAM 값의 범위, 프로세스 행 수와 내림차순 출력을 확인합니다.

`powershell.exe`가 검색되는데 실행이 실패하면 WSL interop가 허용되는 Ubuntu 터미널에서 `make test-live`를 실행하세요. 제한된 샌드박스에서는 WSL의 Windows 연동 소켓이 차단될 수 있습니다.
