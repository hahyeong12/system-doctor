#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
for command do :; done
case "$command" in
    *DoctorFile*)
        read -r mode
        case "$mode" in
            SCAN)
                printf 'FILES|433A5C446F776E6C6F616473|2|0|0\n'
                printf 'FILE|ED959CEAB8802E706E67|2048|2026-12-06 10:30:00|%080d\n' 1
                printf 'FILE|EAB3B5EBB6802E706466|1024|2026-12-06 10:30:00|%080d\n' 2
                printf 'FILES|END\n' ;;
            RECYCLE) printf 'FILES|RECYCLED\n' ;;
            *) exit 10 ;;
        esac
        exit
        ;;
esac
printf 'SD1\nMEM|OK|8388608|4194304\nDISK|C|107374182400|21474836480|1\n'
printf 'CPU|900|1000\nCPU|900|1000\nCPU|900|1000\n'
printf 'PROC|42|1048576|ED959CEAB880|800|1000\nPROCS|OK|0|0\nEND\n'
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH" LC_ALL=C.UTF-8 TERM=xterm
unset NO_COLOR
script -qec 'stty cols 40; ./system-doctor --once' /dev/null > "$tmp/terminal"
grep -q '한글' "$tmp/terminal"
grep -q '█' "$tmp/terminal"
grep -q '50.0%' "$tmp/terminal"
script -qec 'stty cols 120; ./system-doctor --once' /dev/null > "$tmp/wide"
grep -q '한글 (알 수 없는 프로그램)' "$tmp/wide"
grep -q '이 목록의 1위 대비' "$tmp/wide"
NO_COLOR=1 script -qec 'stty cols 40; ./system-doctor --once' /dev/null > "$tmp/plain"
grep -q '\[######------\]' "$tmp/plain"
if grep -q "$(printf '\033')" "$tmp/plain"; then exit 1; fi
for width in 40 120; do
    printf '4\nR\n1-2\nRECYCLE\n0\n0\n' |
        script -qec "stty cols $width; ./system-doctor" /dev/null > "$tmp/batch"
    grep -Fq '경로 C:\Downloads\한글.png' "$tmp/batch"
    grep -Fq '경로 C:\Downloads\공부.pdf' "$tmp/batch"
    grep -q '휴지통 이동 성공 2개' "$tmp/batch"
    grep -q '직전 작업 전후 비교' "$tmp/batch"
    awk '/^C: GiB/ { sub(/\r$/, ""); found = 1; if (length > 40) exit 1 }
         END { if (!found) exit 1 }' "$tmp/batch"
done
printf '40·120열 터미널·한글·Unicode 및 NO_COLOR 표시 테스트 통과\n'
