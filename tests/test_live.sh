#!/bin/sh
set -eu
export LC_ALL=C

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if ! ./system-doctor --once > "$tmp/report"; then
    echo "Windows 실측 수집 실패 또는 필수 지표 누락" >&2
    exit 1
fi

awk '
    /전체\(Windows에서 사용 가능한 물리 용량\)/ { total = $(NF - 1) + 0 }
    /현재 사용 가능/ { available = $(NF - 1) + 0; have_available = 1 }
    /Windows 메모리 사용량 상위/ { table = "ram" }
    /Windows CPU 사용량 상위/ { table = "cpu" }
    /논리 프로세서 수 \(/ { logical = $NF + 0 }
    /^  [A-Z]: .*% 사용/ { disk_count++ }
    /유효 구간 3\/3/ {
        for (i = NF-2; i <= NF; i++) {
            if ($i !~ /^[0-9]+\.[0-9]+%$/ || $i + 0 > 100) invalid = 1
            samples = samples (i == NF-2 ? "" : ", ") $i
            sample_count++
        }
    }
    /^ *[0-9]+ +[0-9]+\.[0-9]+ +/ {
        if (table == "ram") {
            if (ram_count && $2 > previous_ram) invalid = 1
            previous_ram = $2
            ram_count++
        } else if (table == "cpu") {
            value = $3 + 0
            if ($3 !~ /^[0-9]+\.[0-9]+%$/ || value > 100 ||
                (cpu_count && value > previous_cpu)) invalid = 1
            if (!cpu_count) top_cpu = value
            previous_cpu = value
            cpu_count++
        }
    }
    END {
        if (invalid || total <= 0 || !have_available || available < 0 || available > total ||
            ram_count < 1 || ram_count > 10 || cpu_count < 1 || cpu_count > 10 ||
            sample_count != 3 || logical < 1 || disk_count < 1) {
            print "실제 Windows RAM 또는 CPU 출력 검증 실패" > "/dev/stderr"
            exit 1
        }
        printf "실제 Windows 검증 통과 (RAM 전체 %.2f GiB, 사용 가능 %.2f GiB, 메모리 순위 %d개)\n",
               total, available, ram_count
        printf "CPU 구간 %s, 논리 프로세서 %d개, CPU 순위 %d개 (최고 %.2f%%)\n",
               samples, logical, cpu_count, top_cpu
        printf "Windows 로컬 드라이브 %d개 확인\n", disk_count
    }
' "$tmp/report"
