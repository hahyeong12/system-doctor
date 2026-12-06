#!/bin/sh
set -eu

project=$PWD
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
printf 'SD1\n'
case "$SD_CASE" in
    low_ram|defender_ram) printf 'MEM|OK|8388608|1048575\n' ;;
    high_ram) printf 'MEM|OK|20971520|2097152\n' ;;
    interest_laptop) printf 'MEM|OK|8241807|2134800\n' ;;
    interest_usage) printf 'MEM|OK|10485760|3145728\n' ;;
    interest_available) printf 'MEM|OK|6291456|2621439\n' ;;
    interest_one_gib) printf 'MEM|OK|4194304|1048576\n' ;;
    normal_boundary) printf 'MEM|OK|6291456|2621440\n' ;;
    failed) printf 'MEM|ERROR\nCPU|ERROR\nPROCS|ERROR\nEND\n'; exit ;;
    *) printf 'MEM|OK|8388608|4194304\n' ;;
esac
printf 'LOGICAL|4\nDISK|C|107374182400|21474836480|1\n'
case "$SD_CASE" in
    high_cpu) printf 'CPU|150|1000\nCPU|100|1000\nCPU|0|1000\n' ;;
    spike) printf 'CPU|1000|1000\nCPU|10|1000\nCPU|1000|1000\n' ;;
    partial) printf 'CPU|10|1000\nCPU|ERROR\nCPU|10|1000\n' ;;
    *) printf 'CPU|900|1000\nCPU|950|1000\nCPU|1000|1000\n' ;;
esac
printf 'PROC|7|2097152|4348524F4D45|100|1000\n'
printf 'PROC|9|1048576|6D7973716C64|800|1000\n'
printf 'PROC|3|3145728|766D6D656D57534C|0|0\n'
printf 'PROC|2|4194304|436F6465|0|1000\n'
if [ "$SD_CASE" = defender_ram ]; then
    printf 'PROC|15|8388608|4D734D70456E67|0|0\n'
else
    printf 'PROC|15|3145728|4D734D70456E67|0|0\n'
fi
printf 'PROCS|OK|0|0\nEND\n'
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH"

SD_CASE=normal ./system-doctor --once > "$tmp/result"
grep -q '별도의 개선 조치가 필요해 보이지 않습니다' "$tmp/result"
grep -q 'CHROME (Google Chrome 웹 브라우저)' "$tmp/result"
grep -q 'vmmemWSL (WSL Linux 가상 환경)' "$tmp/result"
grep -q 'Code (Visual Studio Code 편집기)' "$tmp/result"
grep -q 'MsMpEng (Windows 보안 · Microsoft Defender)' "$tmp/result"
SD_CASE=defender_ram ./system-doctor --once > "$tmp/defender"
grep -q '종료하거나 보호 기능을 끄지 마세요' "$tmp/defender"
grep -q -e '- *vmmemWSL' "$tmp/result"
grep -q '0.00% *Code' "$tmp/result"

for SD_CASE in low_ram high_ram; do
    SD_CASE="$SD_CASE" ./system-doctor --once > "$tmp/result"
    grep -q '메모리 압박 가능성이 있습니다' "$tmp/result"
    grep -q '먼저 살펴볼 항목: Code (PID 2' "$tmp/result"
done

for SD_CASE in interest_laptop interest_usage interest_available interest_one_gib; do
    SD_CASE="$SD_CASE" ./system-doctor --once > "$tmp/result"
    grep -q '상태: 메모리 여유 제한적 · 관심' "$tmp/result"
    grep -q '사용하지 않는 앱이나 탭이 있는지 확인하고.*다시 진단' "$tmp/result"
    grep -q '부족이 반복되고.*부족할 때만 증설' "$tmp/result"
    grep -q '실제 증설 가능 여부를 알 수 없습니다' "$tmp/result"
    if grep -Eq '메모리 압박 가능성이 있습니다|별도의 개선 조치가 필요해 보이지 않습니다' "$tmp/result"; then
        exit 1
    fi
done
SD_CASE=normal_boundary ./system-doctor --once > "$tmp/result"
grep -q '상태: 정상' "$tmp/result"
if grep -q '메모리 여유 제한적' "$tmp/result"; then exit 1; fi

(
    cd "$tmp"
    printf '6\n0\n' | SD_CASE=interest_laptop "$project/system-doctor" > saved
    grep -q '74.1%.*2.04 GiB 사용 가능 · 메모리 여유 제한적 · 관심' reports/*.txt
)

SD_CASE=high_cpu ./system-doctor --once > "$tmp/result"
grep -q '높은 사용률이 이어졌습니다' "$tmp/result"
grep -q '먼저 살펴볼 항목: mysqld (PID 9, 측정 구간 평균 20.00%)' "$tmp/result"
ids=$(awk '/Windows CPU 사용량 상위/ { cpu=1 } cpu && /%.*\)/ && $1 ~ /^[0-9]+$/ { print $1 }' "$tmp/result")
[ "$ids" = "$(printf '9\n7\n2')" ]

SD_CASE=spike ./system-doctor --once > "$tmp/result"
grep -q '일부 구간만' "$tmp/result"

for SD_CASE in partial failed; do
    status=0
    SD_CASE="$SD_CASE" ./system-doctor --once > "$tmp/result" || status=$?
    [ "$status" -eq 1 ]
    grep -q '고부하 지속 여부를 판단할 수 없습니다' "$tmp/result"
    if [ "$SD_CASE" = failed ]; then
        grep -q 'RAM: 측정 불가' "$tmp/result"
        grep -q '전체 CPU 사용률: 측정 불가' "$tmp/result"
    else
        grep -q '유효 구간 2/3 .*99.0% 99.0%' "$tmp/result"
    fi
done

output=$(printf '2\n15\n3\n0\n1\n\n0\n' | SD_CASE=normal ./system-doctor)
[ "$(printf '%s\n' "$output" | grep -c 'Windows 시스템 진단 중')" -eq 2 ]
[ "$(printf '%s\n' "$output" | grep -c 'Windows 전체 CPU (')" -eq 1 ]
printf '%s\n' "$output" | grep -q 'MsMpEng · Windows 보안'
printf '%s\n' "$output" | grep -q 'vmmemWSL · WSL Linux 가상 환경'
printf '%s\n' "$output" | grep -q '보호 대상 · 종료 금지'
printf 'CPU·RAM 진단 규칙 및 메뉴 테스트 통과\n'
