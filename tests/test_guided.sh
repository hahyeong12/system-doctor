#!/bin/sh
set -eu

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export SD_GUIDED_LOG="$tmp/log"
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
for script do :; done
case "$script" in
    *PROGRAMS*)
        printf 'inventory\n' >> "$SD_GUIDED_LOG"
        printf 'PROGRAMS|0\r\n'
        printf 'Google Chrome\tGoogle LLC\t120\tPC\t2025-03-01\tchrome\tY\tA\r\n'
        printf 'Windows Security\tMicrosoft Corporation\t\tPC\t\t\t?\tP\r\n'
        printf '미등록 연결 도구\t\t\t사용자\t\t\t?\t?\r\n'
        printf 'PROGRAMS|END\r\n'
        ;;
    *DoctorFile*)
        read -r mode
        case "$mode" in
            SCAN)
                printf 'scan\n' >> "$SD_GUIDED_LOG"
                printf 'FILES|433A5C446F776E6C6F616473|1|0|0\n'
                printf 'FILE|505249564154452E706E67|1|2026-01-01 10:10:10|%080d\n' 5
                printf 'FILES|END\n' ;;
            RECYCLE)
                read -r name; read -r stamp; read -r root
                [ "$name" = 505249564154452E706E67 ]
                [ "$stamp" = "$(printf '%080d' 5)" ]
                [ "$root" = 433A5C446F776E6C6F616473 ]
                printf 'recycle\n' >> "$SD_GUIDED_LOG"
                printf 'FILES|RECYCLED\n' ;;
            *) exit 9 ;;
        esac ;;
    *)
        printf 'diagnose\n' >> "$SD_GUIDED_LOG"
        printf 'SD1\nMEM|OK|8388608|4194304\n'
        if [ "${SD_DISK:-normal}" = low ]; then
            printf 'DISK|C|107374182400|1073741824|1\n'
        else
            printf 'DISK|C|107374182400|21474836480|1\n'
        fi
        printf 'CPU|900|1000\nCPU|900|1000\nCPU|900|1000\nLOGICAL|4\n'
        printf 'PROC|42|1048576|6368726F6D65|800|1000|123456\nPROCS|OK|0|0\nEND\n'
        ;;
esac
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH"

printf '1\n\n0\n' | ./system-doctor > "$tmp/output"
grep -q '상태: 정상' "$tmp/output"
grep -q '선택 점검' "$tmp/output"
if grep -q 'PRIVATE.png' "$tmp/output"; then exit 1; fi
[ "$(cat "$SD_GUIDED_LOG")" = diagnose ]

: > "$SD_GUIDED_LOG"
printf '1\nD\n1\n\n0\n' | SD_DISK=low ./system-doctor > "$tmp/output"
grep -q '상태: 주의' "$tmp/output"
grep -q '추천 D' "$tmp/output"
grep -q '파일 정리를 취소했습니다' "$tmp/output"
[ "$(cat "$SD_GUIDED_LOG")" = "$(printf 'diagnose\nscan\ndiagnose')" ]

: > "$SD_GUIDED_LOG"
printf '1\nD\n1\nRECYCLE\n0\n' | SD_DISK=low ./system-doctor > "$tmp/output"
[ "$(cat "$SD_GUIDED_LOG")" = "$(printf 'diagnose\nscan\ndiagnose\nrecycle\ndiagnose\nscan')" ]
grep -q '파일을 휴지통으로 이동했습니다' "$tmp/output"
grep -q '조치: 선택 파일 휴지통 이동 확인' "$tmp/output"
grep -q 'C: GiB' "$tmp/output"

: > "$SD_GUIDED_LOG"
printf '1\nP\n\n0\n' | ./system-doctor > "$tmp/output"
[ "$(cat "$SD_GUIDED_LOG")" = "$(printf 'diagnose\ninventory')" ]
grep -q 'Google Chrome · 일반 앱' "$tmp/output"
grep -q 'RAM 상위 1개 1.0 MiB · CPU 20.00%' "$tmp/output"
grep -q '시작 등록: 실행 파일 이름 일치' "$tmp/output"
grep -q 'Windows Security · 보호 대상' "$tmp/output"
grep -q '미등록 연결 도구 · 확인 필요' "$tmp/output"
grep -q '설치 날짜는 사용 기록이 아닙니다' "$tmp/output"

printf '3\nGOOGLE\n0\n' | ./system-doctor > "$tmp/output"
grep -q 'Google Chrome' "$tmp/output"
if grep -q 'Windows Security' "$tmp/output"; then exit 1; fi
printf '3\nGOOGLE\nSecurity\n0\n0\n' | ./system-doctor > "$tmp/output"
grep -q 'Google Chrome' "$tmp/output"
grep -q 'Windows Security · 보호 대상' "$tmp/output"
grep -q '정보 조회만 지원' "$tmp/output"
printf '안내형 진단·승인 순서·설치 정보 연결 테스트 통과\n'
