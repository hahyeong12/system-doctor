#!/bin/sh
set -eu

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export SD_ACTION_TEST_DIR="$tmp"
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
for script do :; done
case "$script" in
    *ms-settings:startupapps*)
        printf 'startup\n' >> "$SD_ACTION_TEST_DIR/requests"
        printf '%s' "$script" > "$SD_ACTION_TEST_DIR/startup"
        printf 'ACT|OPEN\r\n' ;;
    *Taskmgr.exe*)
        printf 'taskmgr\n' >> "$SD_ACTION_TEST_DIR/requests"
        printf '%s' "$script" > "$SD_ACTION_TEST_DIR/taskmgr"
        printf 'ACT|OPEN\r\n' ;;
    *'Start-Sleep -Seconds 30'*)
        printf 'test\n' >> "$SD_ACTION_TEST_DIR/requests"
        printf '%s' "$script" > "$SD_ACTION_TEST_DIR/test"
        case "${SD_ACTION_REPLY:-ok}" in
            ok) printf 'ACT|STOP|1234\r\n' ;;
            fail) printf 'ACT|ERROR\r\n' ;;
            invalid) printf 'ACT|STOP|4294967296\r\n' ;;
        esac ;;
    *'GetValueNames()'*)
        [ "${SD_STARTUP:-ok}" = ok ] || exit 1
        printf 'Run: Demo\nStartup: Demo.lnk\n' ;;
    *Close-Verified*)
        read -r mode; read -r pid; read -r ticks; read -r name
        [ "$mode:$pid:$ticks:$name" = CLOSE:42:123456:Code ]
        printf 'close\n' >> "$SD_ACTION_TEST_DIR/requests"
        printf 'APP|%s\r\n' "${SD_CLOSE_REPLY:-EXITED}" ;;
    *"'SD1'"*)
        printf 'SD1\nMEM|OK|8388608|4194304\nLOGICAL|4\n'
        printf 'CPU|900|1000\nCPU|900|1000\nCPU|900|1000\n'
        printf 'PROC|42|1048576|436F6465|800|1000|123456\nPROCS|OK|0|0\nEND\n' ;;
    *) exit 77 ;;
esac
MOCK
chmod +x "$tmp/powershell.exe"
real_powershell=''
if [ "${1:-}" = --check-windows-syntax ]; then
    real_powershell=$(command -v powershell.exe)
fi
export PATH="$tmp:$PATH"

printf '1\nC\n\n1\nC\nTEST\000x\n0\n' | ./system-doctor > "$tmp/output"
[ "$(grep -c '테스트 조치를 취소했습니다' "$tmp/output")" -eq 2 ]
[ ! -e "$tmp/requests" ]
printf '1\nC\n' | ./system-doctor > "$tmp/output"
grep -q '테스트 조치를 취소했습니다' "$tmp/output"
[ ! -e "$tmp/requests" ]

printf '1\nA\n1\nB\n1\nC\nTEST\n0\n' | ./system-doctor > "$tmp/output"
[ "$(cat "$tmp/requests")" = "$(printf 'startup\ntaskmgr\ntest')" ]
grep -q 'Code (PID 42)' "$tmp/output"
[ "$(grep -c 'Windows에 화면 열기를 요청했습니다' "$tmp/output")" -eq 2 ]
grep -q '전용 테스트 프로세스 종료를 확인했습니다 (PID 1234)' "$tmp/output"

for reply in fail invalid; do
    printf '1\nC\nTEST\n0\n' | SD_ACTION_REPLY="$reply" ./system-doctor > "$tmp/output"
    grep -q '테스트 프로세스 종료를 확인하지 못했습니다' "$tmp/output"
done
before=$(wc -l < "$tmp/requests")
printf '1\nE\n42\n\n1\nE\n999\n0\n' | ./system-doctor > "$tmp/output"
grep -q '앱 종료 요청을 취소했습니다' "$tmp/output"
grep -q '표시된 PID만 선택' "$tmp/output"
[ "$(wc -l < "$tmp/requests")" -eq "$before" ]
for reply in EXITED REQUESTED DENIED; do
    printf '1\nE\n42\nCLOSE\n0\n' | SD_CLOSE_REPLY="$reply" ./system-doctor > "$tmp/output"
    grep -q '전후 비교' "$tmp/output"
    case "$reply" in
        EXITED) grep -q '앱이 정상 종료됐습니다' "$tmp/output" ;;
        REQUESTED) grep -q '아직 종료되지 않았습니다' "$tmp/output" ;;
        DENIED) grep -q '창 닫기 요청을 거부했거나' "$tmp/output" ;;
    esac
done
printf '1\nF\n0\n' | ./system-doctor > "$tmp/output"
grep -q 'Run: Demo' "$tmp/output"
printf '1\nF\n0\n' | SD_STARTUP=failed ./system-doctor > "$tmp/output"
grep -q '시작 항목을 조회하지 못했습니다' "$tmp/output"
printf '모의 Windows 조치 요청·취소·종료 확인 테스트 통과\n'

if [ -n "$real_powershell" ]; then
    # Parse only. Never execute any extracted Windows action.
    for action in startup taskmgr test; do
        quoted=$(sed "s/'/''/g" "$tmp/$action")
        "$real_powershell" -NoProfile -NonInteractive -Command "\$t=\$null;\$e=\$null;
            [void][System.Management.Automation.Language.Parser]::ParseInput('$quoted',[ref]\$t,[ref]\$e);
            if (\$e.Count) { \$e | Write-Error; exit 1 };
            if (-not [System.Diagnostics.Process].GetProperty('SafeHandle')) { exit 1 }"
    done
    printf '실제 Windows PowerShell 조치 스크립트 구문 및 SafeHandle API 확인 통과\n'
fi
