#!/bin/sh
set -eu
project=$PWD
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export SD_BATCH_DIR="$tmp"
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
set -eu
for script do :; done
case "$script" in
    *DoctorFile*)
        read -r mode
        case "$mode" in
            SCAN)
                printf 'scan\n' >> "$SD_BATCH_DIR/calls"
                printf 'FILES|433A5C446F776E6C6F616473|5|1|0\n'
                while read -r name size id; do
                    if ! grep -qx "$id" "$SD_BATCH_DIR/moved"; then
                        printf 'FILE|%s|%s|2026-12-06 10:30:00|%080d\n' "$name" "$size" "$id"
                    fi
                done < "$SD_BATCH_DIR/files"
                printf 'FILES|END\n'
                ;;
            RECYCLE)
                read -r name; read -r stamp; read -r root
                [ "$root" = 433A5C446F776E6C6F616473 ]
                set -- $(awk -v name="$name" '$1==name {print $2,$3}' "$SD_BATCH_DIR/files")
                [ "$#" -eq 2 ]
                id=$2
                printf 'recycle-%s\n' "$id" >> "$SD_BATCH_DIR/calls"
                if [ "$id" -eq 2 ]; then
                    # Simulate a replacement after enumeration. Windows must reject the old identity.
                    [ "$stamp" != "$(printf '%080d' 22)" ]
                    printf 'FILES|ERROR\n'
                    exit 1
                fi
                [ "$stamp" = "$(printf '%080d' "$id")" ]
                printf '%s\n' "$id" >> "$SD_BATCH_DIR/moved"
                printf 'FILES|RECYCLED\n'
                ;;
            *) exit 90 ;;
        esac
        ;;
    *DoctorDiskOnly*)
        printf 'disk\n' >> "$SD_BATCH_DIR/calls"
        printf 'SD1\nDISK|C|107374182400|64424509440|1\nMEM|ERROR\nPROCS|ERROR\nEND\n'
        ;;
    *)
        printf 'full\n' >> "$SD_BATCH_DIR/calls"
        n=$(grep -c '^full$' "$SD_BATCH_DIR/calls")
        printf 'SD1\nDISK|C|107374182400|%s|1\n' "$(((10+n)*1073741824))"
        printf 'MEM|OK|8388608|4194304\nCPU|900|1000\nCPU|900|1000\nCPU|900|1000\nPROCS|ERROR\nEND\n'
        ;;
esac
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH"
cd "$tmp"
: > moved
: > calls
cat > files <<'FILES'
ED959CEAB8802E706E67 100 1
61737369676E6D656E742E706466 80 2
6F6C645F766964656F2E6D7034 60 3
666F757274682E706E67 40 4
FILES

# Invalid tokens and Enter never dispatch an action or leave the file submenu.
printf '1\nD\n\n5\n3-1\n1,,2\n1,\n1+a\n1-3,2,3,1\n\n0\n0\n' |
    "$project/system-doctor" > output
[ "$(cat calls)" = "$(printf 'full\nscan\nfull')" ]
[ "$(grep -c '표시된 파일 번호와 오름차순 범위' output)" -eq 5 ]
grep -q '파일 선택을 취소했습니다' output
grep -q '파일 정리를 취소했습니다' output
grep -q '선택한 파일 3개 · 합계 240바이트' output
grep -Fq '경로 C:\Downloads\assignment.pdf' output
grep -q '과제나 개인 문서일 수 있습니다' output
[ ! -s moved ]

: > calls
printf '1\nD\n1,3,2-3\nRECYCLE\n2\nRECYCLE\n0\n4\n0\n5\n6\n0\n' |
    "$project/system-doctor" > output
[ "$(cat calls)" = "$(printf 'full\nscan\nfull\nrecycle-1\nrecycle-2\nrecycle-3\nfull\nscan\nfull\nrecycle-4\nfull\nscan\ndisk\nfull')" ]
[ "$(cat moved)" = "$(printf '1\n3\n4')" ]
grep -q '휴지통 이동 성공 2개 · 실패/미확인 1개' output
grep -q '선택한 파일 합계: 240바이트' output
grep -q '이동이 확인된 파일 합계: 160바이트' output
grep -q '  2. fourth.png' output
grep -q '  1. assignment.pdf' output
grep -q '이번 정리 세션 전체의 변화 (첫 승인 기준부터)' output
grep -q '휴지통 이동 성공 3개 · 실패/미확인 1개' output
grep -Eq 'C: GiB +12.00 +15.00 +[+]3.00' output
grep -q '남음 60.00 GiB' output
grep -Eq 'C: GiB +14.00 +16.00 +[+]2.00' output
grep -q '휴지통 이동 성공 1개 · 실패/미확인 0개' reports/*.txt
if grep -Eq 'fourth|Downloads|assignment|한글' reports/*.txt; then exit 1; fi
printf '일괄 범위·중복·취소·부분 실패·후보 갱신·세션 및 비교 보존 테스트 통과\n'
