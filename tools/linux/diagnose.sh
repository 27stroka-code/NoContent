#!/bin/sh
# Read-only target-machine inventory. No package/driver installation.
set -u
report="${1:-nocontent-hardware.txt}"
{
    date -u
    uname -a
    cat /etc/os-release
    printf '\nCPU / instruction flags\n'
    command -v lscpu >/dev/null && lscpu
    sed -n '1,28p' /proc/cpuinfo
    printf '\nRAM\n'
    head -n 5 /proc/meminfo
    printf '\nDisplay session\n'
    printf 'DISPLAY=%s XDG_SESSION_TYPE=%s\n' "${DISPLAY:-}" "${XDG_SESSION_TYPE:-}"
    printf '\nOpenGL\n'
    if command -v glxinfo >/dev/null; then glxinfo -B; else echo 'glxinfo unavailable (mesa-utils)'; fi
    printf '\nNVIDIA\n'
    if command -v nvidia-smi >/dev/null; then nvidia-smi --query-gpu=name,memory.total,driver_version --format=csv; fi
} >"$report" 2>&1
printf 'Saved: %s\n' "$report"
