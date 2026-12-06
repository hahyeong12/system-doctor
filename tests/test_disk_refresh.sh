#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export SD_DISK_TEST="$tmp"
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
set -eu
for script do :; done
case "$script" in
    *DoctorDiskOnly*)
        case "$script" in *GetSystemTimes*|*Get-Process*) exit 92 ;; esac
        printf 'disk\n' >> "$SD_DISK_TEST/calls"
        n=$(grep -c '^disk$' "$SD_DISK_TEST/calls")
        [ "$n" -eq 1 ] && [ "${SD_DISK_FAIL:-0}" -eq 0 ] || exit 1
        printf 'SD1\nDISK|C|107374182400|12884901888|1\nMEM|ERROR\nPROCS|ERROR\nEND\n'
        ;;
    *)
        printf 'full\n' >> "$SD_DISK_TEST/calls"
        n=$(grep -c '^full$' "$SD_DISK_TEST/calls")
        [ "$n" -eq 1 ] || [ "${SD_FULL_FAIL:-0}" -eq 0 ] || exit 1
        printf 'SD1\nDISK|C|107374182400|%s|1\n' "$(((9+n)*1073741824))"
        printf 'MEM|OK|8388608|4194304\nCPU|900|1000\nCPU|900|1000\nCPU|900|1000\nPROCS|ERROR\nEND\n'
        ;;
esac
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH"

printf '4\n\n4\n\n0\n' | ./system-doctor > "$tmp/output"
[ "$(cat "$tmp/calls")" = "$(printf 'disk\ndisk')" ]
grep -q '갱신 실패 · 이전 측정값입니다' "$tmp/output"
[ "$(grep -c '남음 12.00 GiB' "$tmp/output")" -eq 2 ]
[ "$(grep -c '저장공간 수집 시각' "$tmp/output")" -eq 2 ]

: > "$tmp/calls"
printf '1\n\n4\n\n5\n0\n' | ./system-doctor > "$tmp/output"
[ "$(cat "$tmp/calls")" = "$(printf 'full\ndisk\nfull')" ]
grep -q '상태: 정상' "$tmp/output"
grep -q 'C: 90.0% 사용 · 정상 범위' "$tmp/output"
grep -q '전체 100.00 GiB' "$tmp/output"
grep -q '사용 90.00 GiB · 남음 10.00 GiB' "$tmp/output"
grep -Eq 'C: GiB +10.00 +11.00 +[+]1.00' "$tmp/output"

: > "$tmp/calls"
printf '1\n0\n1\n0\n4\n0\n0\n' |
    SD_DISK_FAIL=1 SD_FULL_FAIL=1 ./system-doctor > "$tmp/output" 2> "$tmp/errors"
grep -q '진단 실패' "$tmp/errors"
grep -q '갱신 실패 · 이전 측정값입니다' "$tmp/output"
[ "$(grep -c '남음 10.00 GiB' "$tmp/output")" -eq 2 ]
printf '저장공간 갱신·이전 값 안내·비교 기준 보존 테스트 통과\n'
