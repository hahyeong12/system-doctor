#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export SD_STORAGE_TMP="$tmp"
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
for script do :; done
case "$script" in
    *DoctorFile*)
        read -r mode
        case "$mode" in
            SCAN)
                [ "${SD_SCAN:-ok}" != deny ] || exit 1
                printf 'FILES|433A5C446F776E6C6F616473|2|0|0\n'
                if [ "${SD_SCAN:-ok}" = long ]; then
                    long=$(awk 'BEGIN {for (i=0;i<240;i++) printf "41"}')
                    printf 'FILE|%s2E706E67|3145728|2026-12-06 10:30:00|%080d\n' "$long" 1
                elif [ "${SD_SCAN:-ok}" != empty ]; then
                    printf 'FILE|ED959CEAB8802027245B785D2E706E67|3145728|2026-12-06 10:30:00|%080d\n' 1
                fi
                printf 'FILES|END\n' ;;
            RECYCLE)
                read -r name; read -r stamp; read -r root
                [ "$name" = ED959CEAB8802027245B785D2E706E67 ]
                [ "$root" = 433A5C446F776E6C6F616473 ]
                [ "$stamp" = "$(printf '%080d' 1)" ]
                printf 'recycle\n' >> "$SD_STORAGE_TMP/requests"
                [ "${SD_RECYCLE:-ok}" = ok ] || exit 1
                printf 'FILES|RECYCLED\n' ;;
            *) exit 9 ;;
        esac ;;
    *)
        printf 'SD1\nMEM|OK|8388608|4194304\n'
        printf 'DISK|C|107374182400|2147483648|1\nDISK|D|107374182400|53687091200|2\nPROCS|ERROR\nEND\n' ;;
esac
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH"
./system-doctor --scan-downloads > "$tmp/output"
grep -Fq "한글 '\$[x].png" "$tmp/output"
SD_SCAN=long ./system-doctor --scan-downloads > "$tmp/output"
long=$(awk 'BEGIN {for (i=0;i<240;i++) printf "A"}')
grep -Fq "$long.png" "$tmp/output"
SD_SCAN=empty ./system-doctor --scan-downloads > "$tmp/output"
grep -q '정리 후보가 없습니다' "$tmp/output"
if SD_SCAN=deny ./system-doctor --scan-downloads > "$tmp/output"; then exit 1; fi

printf '4\nD\nR\n1\n\n0\n0\n' | ./system-doctor > "$tmp/output"
grep -q '파일 정리를 취소했습니다' "$tmp/output"
grep -q 'C: .*주의 · 남은 용량 확인' "$tmp/output"
grep -q 'D: .*정상 범위' "$tmp/output"
[ ! -e "$tmp/requests" ]

printf '4\nD\nR\n1\nRECYCLE\n0\n0\n' | ./system-doctor > "$tmp/output"
grep -q '파일을 휴지통으로 이동했습니다' "$tmp/output"
printf '4\nD\nR\n1\nRECYCLE\n0\n0\n' | SD_RECYCLE=failed ./system-doctor > "$tmp/output"
grep -q '휴지통 이동을 확인하지 못했습니다' "$tmp/output"
[ "$(wc -l < "$tmp/requests")" -eq 2 ]
printf '저장공간·다운로드 스캔·휴지통 승인 및 실패 테스트 통과\n'
