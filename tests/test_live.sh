#!/bin/sh
set -eu
export LC_ALL=C

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if ! ./system-doctor --once > "$tmp/report"; then
    cat "$tmp/report" >&2
    exit 1
fi

awk '
    /전체\(Windows에서 사용 가능한 물리 용량\)/ { total = $(NF - 1) + 0 }
    /현재 사용 가능/ { available = $(NF - 1) + 0; have_available = 1 }
    /^ *[0-9]+ +[0-9]+\.[0-9]+ +/ {
        if (count && $2 > previous) order_error = 1
        previous = $2
        count++
    }
    END {
        if (total <= 0 || !have_available || available < 0 || available > total ||
            count < 1 || count > 10 || order_error) {
            print "Windows RAM 또는 프로세스 출력 검증 실패" > "/dev/stderr"
            exit 1
        }
        printf "실제 Windows 데이터 검증 통과 (전체 %.2f GiB, 사용 가능 %.2f GiB, 프로세스 %d개)\n",
               total, available, count
    }
' "$tmp/report"
