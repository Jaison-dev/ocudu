# SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
# SPDX-License-Identifier: BSD-3-Clause-Open-MPI

# Shared helpers for docker/scripts/install_*dependencies.sh.

# Return "name=version" if PKG_VERSIONS contains an entry for the given package name,
# otherwise return the bare name. PKG_VERSIONS is a space-separated list of "name=version" pairs.
_pkg_ver() {
    local name="$1"
    local pair
    for pair in $PKG_VERSIONS; do
        case "$pair" in
            "${name}="*) echo "${pair}"; return ;;
        esac
    done
    echo "$name"
}

# Return "name==version" if PKG_VERSIONS contains an entry for the given pip package name,
# otherwise return the bare name. Uses pip's == version pin syntax.
_pip_ver() {
    local name="$1"
    local pair
    for pair in $PKG_VERSIONS; do
        case "$pair" in
            "${name}="*) echo "${name}==${pair#*=}"; return ;;
        esac
    done
    echo "$name"
}

_ubuntu_apt_cleanup() {
    apt-get autoremove -y && apt-get clean && rm -rf /var/lib/apt/lists/*
}

# Return the newest available Debian/Ubuntu libboost-<component> runtime package.
_ubuntu_libboost_runtime_pkg() {
    local component="$1"
    apt-cache search --names-only "^libboost-${component}1\\." 2>/dev/null \
        | awk '/\.0(t64)? / {print $1}' | sort -V | tail -1
}

# Return the available Debian/Ubuntu libmbedcrypto runtime package.
_ubuntu_libmbedcrypto_pkg() {
    apt-cache search --names-only '^libmbedcrypto[0-9]' 2>/dev/null \
        | awk '{print $1}' | sort -V | tail -1
}

# Deduplicate Debian/Ubuntu package names while preserving order.
_ubuntu_dedupe_pkgs() {
    local -a result=() seen=() pkg s
    for pkg in "$@"; do
        [[ -z "$pkg" ]] && continue
        for s in "${seen[@]}"; do
            [[ "$s" == "$pkg" ]] && continue 2
        done
        seen+=("$pkg")
        result+=("$pkg")
    done
    ((${#result[@]})) && printf '%s\n' "${result[@]}"
}

# Filter candidate packages against a required/optional allowlist.
# Usage: _ubuntu_trim_packages_from_allowlist required_array optional_array [candidates...]
# Always emits the required packages; optional packages are kept only when present
# in the candidate list.
_ubuntu_trim_packages_from_allowlist() {
    local required_name=$1 optional_name=$2
    shift 2
    local -n _required=$required_name
    local -n _optional=$optional_name
    local -a input=("$@")
    local -a result=("${_required[@]}")

    if ((${#input[@]})); then
        local candidate opt
        for candidate in "${input[@]}"; do
            for opt in "${_optional[@]}"; do
                if [[ "$candidate" == "$opt" ]]; then
                    result+=("$candidate")
                    break
                fi
            done
        done
    fi

    _ubuntu_dedupe_pkgs "${result[@]}"
}

# Minimal Ubuntu 24.04 runtime allowlist for OCUDU gNB images.
# Covers OCUDU/UHD/DPDK shared libraries, Helm entrypoint.sh utilities, and
# container helpers. Optional packages are installed only when requested.
_trim_ubuntu_2404_runtime_packages() {
    local -a required=(
        ca-certificates
        coreutils
        curl
        grep
        ibverbs-providers
        iproute2
        libatomic1
        libboost-chrono1.83.0t64
        libboost-filesystem1.83.0
        libboost-serialization1.83.0
        libboost-thread1.83.0
        libcap2-bin
        libfdt1
        libfftw3-single3
        libmbedcrypto7t64
        libnuma1
        libsctp1
        libusb-1.0-0
        libyaml-cpp0.8
        pciutils
        procps
        rdma-core
        sed
        tini
        util-linux
    )
    local -a optional=(
        cpufrequtils
        ntpdate
        ntpsec-ntpdate
    )

    _ubuntu_trim_packages_from_allowlist required optional "$@"
}

# Minimal Ubuntu 26.04 runtime allowlist for OCUDU gNB images.
_trim_ubuntu_2604_runtime_packages() {
    local -a required=(
        ca-certificates
        coreutils
        curl
        grep
        ibverbs-providers
        iproute2
        libatomic1
        libboost-chrono1.90.0
        libboost-filesystem1.90.0
        libboost-serialization1.90.0
        libboost-thread1.90.0
        libcap2-bin
        libfdt1
        libfftw3-single3
        libmbedcrypto16
        libnuma1
        libsctp1
        libusb-1.0-0
        libyaml-cpp0.8
        pciutils
        procps
        rdma-core
        sed
        tini
        util-linux
    )
    local -a optional=(
        cpufrequtils
        ntpdate
        ntpsec-ntpdate
    )

    _ubuntu_trim_packages_from_allowlist required optional "$@"
}

# Trim a candidate Ubuntu runtime package list for the running release.
# With no candidates, prints the minimal allowlist for that release.
# With candidates, drops packages outside the allowlist while preserving all
# required packages (including entrypoint utilities and linked libraries).
_trim_ubuntu_runtime_packages() {
    local version_id=""

    # shellcheck source=/dev/null
    if [[ -f /etc/os-release ]]; then
        # shellcheck source=/dev/null
        . /etc/os-release
        version_id="${VERSION_ID:-}"
    fi

    case "$version_id" in
        24.04)
            _trim_ubuntu_2404_runtime_packages "$@"
            ;;
        26.04)
            _trim_ubuntu_2604_runtime_packages "$@"
            ;;
        *)
            if [[ "${ID:-}" == "ubuntu" ]]; then
                echo "Unsupported OS version: ${version_id:-unknown}" >&2
            fi
            _ubuntu_dedupe_pkgs "$@"
            ;;
    esac
}

install_ubuntu_pkgs() {
    if ((${#@} == 0)); then
        return 0
    fi

    local -a versioned_pkgs=()
    local pkg
    for pkg in "$@"; do
        versioned_pkgs+=("$(_pkg_ver "$pkg")")
    done

    apt-get update
    apt-get install -y --no-install-recommends "${versioned_pkgs[@]}"
    _ubuntu_apt_cleanup
}

install_fedora_pkgs() {
    if ((${#@} == 0)); then
        return 0
    fi

    local -a versioned_pkgs=()
    local pkg
    for pkg in "$@"; do
        versioned_pkgs+=("$(_pkg_ver "$pkg")")
    done

    dnf -y install "${versioned_pkgs[@]}"
    dnf clean all
}

install_arch_pkgs() {
    if ((${#@} == 0)); then
        return 0
    fi

    local -a versioned_pkgs=()
    local pkg
    for pkg in "$@"; do
        versioned_pkgs+=("$(_pkg_ver "$pkg")")
    done

    pacman -Syu --noconfirm "${versioned_pkgs[@]}"
    pacman -Scc --noconfirm
}

install_rhel_pkgs() {
    if ((${#@} == 0)); then
        return 0
    fi

    local -a versioned_pkgs=()
    local pkg
    for pkg in "$@"; do
        versioned_pkgs+=("$(_pkg_ver "$pkg")")
    done

    dnf -y install "${versioned_pkgs[@]}"
    dnf clean all
}

# Install pip packages. Optional leading "--flag" arguments are passed to pip3.
# Without extra flags, falls back to --break-system-packages on failure (Debian/Ubuntu).
install_pip_pkgs() {
    local -a pip_extra_args=()
    local -a pkgs=()

    for arg in "$@"; do
        case "$arg" in
            --*) pip_extra_args+=("$arg") ;;
            *) pkgs+=("$arg") ;;
        esac
    done

    if ((${#pkgs[@]} == 0)); then
        return 0
    fi

    local -a versioned_pip_pkgs=()
    local pkg
    for pkg in "${pkgs[@]}"; do
        versioned_pip_pkgs+=("$(_pip_ver "$pkg")")
    done

    if ((${#pip_extra_args[@]})); then
        pip3 install "${pip_extra_args[@]}" "${versioned_pip_pkgs[@]}"
    else
        pip3 install "${versioned_pip_pkgs[@]}" || pip3 install --break-system-packages "${versioned_pip_pkgs[@]}"
    fi
}
