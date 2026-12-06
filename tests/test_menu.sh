#!/bin/sh
set -eu

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
printf 'SD1\r\nMEM|OK|16384000|512000\r\n'
i=1
while [ "$i" -le 12 ]; do
    printf 'PROC|%d|%d|ED959CEAB880\r\n' "$i" "$((i * 1048576))"
    i=$((i + 1))
done
printf 'PROCS|OK|0|0\r\nEND\r\n'
MOCK
chmod +x "$tmp/powershell.exe"
export PATH="$tmp:$PATH"
output=$(printf 'invalid\n1\n\n2\n\n1\n\n2\n\n0\n' | ./system-doctor)
[ "$(printf '%s\n' "$output" | grep -c '수집 시각')" -eq 4 ]
[ "$(printf '%s\n' "$output" | grep -c '메모리 압박 가능성이 있습니다')" -eq 2 ]
[ "$(printf '%s\n' "$output" | grep -c '표시된 메뉴 번호를 입력하세요')" -eq 1 ]
pids=$(printf '%s\n' "$output" | awk '/한글 \(알 수 없는 프로그램\)$/ { print $1 }')
expected=$(printf '12\n11\n10\n9\n8\n7\n6\n5\n4\n3')
[ "$pids" = "$(printf '%s\n%s\n' "$expected" "$expected")" ]
printf '메뉴 및 모의 PowerShell 테스트 통과\n'
