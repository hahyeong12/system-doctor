#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/powershell.exe" <<'MOCK'
#!/bin/sh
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
printf '40·120열 터미널·한글·Unicode 및 NO_COLOR 표시 테스트 통과\n'
