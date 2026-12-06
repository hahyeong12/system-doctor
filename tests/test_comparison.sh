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
    *'Start-Sleep -Seconds 30'*) printf 'ACT|STOP|1234\r\n'; exit ;;
esac

n=0
if [ -f "$SD_COMPARE_DIR/count" ]; then
    read -r n < "$SD_COMPARE_DIR/count"
fi
printf '%s\n' "$((n+1))" > "$SD_COMPARE_DIR/count"
printf 'SD1\n'
case "$n" in
    -1|0) printf 'DISK|C|107374182400|10737418240|1\nMEM|OK|8388608|4194304\nCPU|500|1000\nCPU|500|1000\nCPU|500|1000\n' ;;
    1) printf 'DISK|C|107374182400|11811160064|1\nMEM|OK|8388608|5242880\nCPU|750|1000\nCPU|750|1000\nCPU|750|1000\n' ;;
    2) printf 'DISK|C|107374182400|11811160064|2\nMEM|OK|8388608|3145728\nCPU|750|1000\nCPU|ERROR\nCPU|750|1000\n' ;;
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
base=$(date +%s)
for offset in -1 0 1 2 3 4 5; do
    utc=$(date -u -d "@$((base + offset))" '+%Y%m%dT%H%M%SZ')
    printf 'reserved\n' > "reports/system-doctor-$utc-000.txt"
done
printf '%s\n' -1 > count
printf '1\nC\nTEST\n6\n5\n6\n5\n6\n6\n0\n' |
    "$project/system-doctor" > output

grep -Eq 'RAM GiB +4.00 +5.00 +[+]1.00' output
grep -Eq 'CPU % +50.00% +25.00% +-25.00 pp' output
grep -Eq 'C: GiB +10.00 +11.00 +[+]1.00' output
grep -Eq 'C: GiB +비교 불가' output
grep -Eq 'RAM GiB +4.00 +3.00 +-1.00' output
grep -Eq 'CPU % +비교 불가' output
grep -Eq 'RAM % +비교 불가' output
grep -Eq 'CPU % +50.00% +40.00% +-10.00 pp' output
grep -q '변화량을 조치 자체의 효과로 판단할 수 없습니다' output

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
grep -q '전용 테스트 프로세스 종료 확인' "$first_report"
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
    (cd "$directory"; printf '6\n0\n' | "$project/system-doctor") > output
    grep -q '보고서를 저장하지 못했습니다' output
done
[ -z "$(ls -A target)" ]
[ -z "$(ls -A open-case/reports)" ]
printf '전후 비교·측정 누락·보고서 개인정보 및 파일 안전 테스트 통과\n'
