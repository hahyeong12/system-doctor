#!/bin/sh
set -eu

project=$PWD
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export SD_COMPARE_DIR="$tmp"
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
for script do :; done
case "$script" in
    *ms-settings:startupapps*) printf 'ACT|OPEN\r\n'; exit ;;
esac

n=0
if [ -f "$SD_COMPARE_DIR/count" ]; then
    read -r n < "$SD_COMPARE_DIR/count"
fi
printf '%s\n' "$((n+1))" > "$SD_COMPARE_DIR/count"
printf 'SD1\n'
case "$n" in
    0) printf 'MEM|OK|8388608|4194304\nCPU|500|1000\nCPU|500|1000\nCPU|500|1000\n' ;;
    1) printf 'MEM|OK|8388608|5242880\nCPU|750|1000\nCPU|750|1000\nCPU|750|1000\n' ;;
    2) printf 'MEM|OK|8388608|3145728\nCPU|750|1000\nCPU|ERROR\nCPU|750|1000\n' ;;
    3) printf 'MEM|ERROR\nCPU|600|1000\nCPU|600|1000\nCPU|600|1000\n' ;;
    *) exit 77 ;;
esac
printf 'PROC|42|1048576|5072697661746550726F63657373\nPROCS|OK|0|0\nEND\n'
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH"
cd "$tmp"

# Seed likely timestamps so the exclusive-create collision path must be used.
mkdir -m 700 reports
for offset in -1 0 1 2 3 4 5; do
    utc=$(date -u -d "$offset seconds" '+%Y%m%dT%H%M%SZ')
    printf 'reserved\n' > "reports/system-doctor-$utc-000.txt"
done
printf '7\nA\n8\n\n5\n9\n9\n8\nB\n5\n9\n5\n9\n6\n' |
    "$project/system-doctor" > output

grep -q '메뉴 5에서 재진단하세요' output
grep -q 'RAM 사용량: 4.00 → 3.00 GiB (-1.00 GiB)' output
grep -q 'RAM 사용 가능량: 4.00 → 5.00 GiB (+1.00 GiB)' output
grep -q 'CPU 평균: 50.0% → 25.0% (-25.0 퍼센트포인트)' output
grep -q '현재 측정을 기준값으로 갱신했습니다' output
grep -q 'RAM 사용량: 3.00 → 5.00 GiB (+2.00 GiB)' output
grep -q 'CPU 변화량: 비교 불가 (유효 구간 3 → 2 / 3)' output
grep -q 'RAM 변화량: 비교 불가 (측정값 누락)' output
grep -q 'CPU 평균: 25.0% → 40.0% (+15.0 퍼센트포인트)' output
grep -q 'RAM 차이를 특정 조치의 효과로 판단할 수 없습니다' output

paths=$(sed -n 's/^.*보고서를 저장했습니다 (\(reports\/[^)]*\)).*$/\1/p' output)
[ "$(printf '%s\n' "$paths" | sort -u | wc -l)" -eq 4 ]
for path in $paths; do
    case "$path" in *-000.txt) exit 1 ;; esac
    [ "$(stat -c %a "$path")" = 600 ]
    grep -q '진단 시간:' "$path"
    grep -q '자원 상태 및 진단 결론' "$path"
    if grep -Eq 'PrivateProcess|PID|/home/' "$path"; then
        exit 1
    fi
done
first_report=$(printf '%s\n' "$paths" | head -n 1)
grep -q '시작 프로그램 화면 열기 요청 완료' "$first_report"
for path in reports/*-000.txt; do
    [ "$(cat "$path")" = reserved ]
done

for directory in link-case open-case; do
    mkdir "$directory"
    if [ "$directory" = link-case ]; then
        mkdir target
        ln -s "$tmp/target" "$directory/reports"
    else
        mkdir -m 755 "$directory/reports"
    fi
    printf '0\n' > count
    (cd "$directory"; printf '9\n6\n' | "$project/system-doctor") > output
    grep -q '보고서를 저장하지 못했습니다' output
done
[ -z "$(ls -A target)" ]
[ -z "$(ls -A open-case/reports)" ]
printf '전후 비교·측정 누락·보고서 개인정보 및 파일 안전 테스트 통과\n'
