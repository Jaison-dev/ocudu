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
    apt-get autoremove -y && apt-get clean && rm -rf /var/lib/apt/lists/*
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

# Default package manager command; hummingbird_prepare_dnf may override with excludes.
DNF=${DNF:-dnf}

install_rhel_pkgs() {
    if ((${#@} == 0)); then
        return 0
    fi

    local -a versioned_pkgs=()
    local pkg
    for pkg in "$@"; do
        versioned_pkgs+=("$(_pkg_ver "$pkg")")
    done

    # shellcheck disable=SC2086
    ${DNF} -y install "${versioned_pkgs[@]}"
    # shellcheck disable=SC2086
    ${DNF} clean all
}

_enable_centos_repos() {
    if ! rpm -q epel-release >/dev/null 2>&1; then
        # shellcheck disable=SC2086
        ${DNF} install -y dnf-plugins-core epel-release
        # shellcheck disable=SC2086
        ${DNF} config-manager --set-enabled crb >/dev/null 2>&1 || crb enable >/dev/null 2>&1 || true
    fi
}

# Install packages via dnf on Fedora, CentOS Stream, and Hummingbird.
# Optional leading --no-repos skips CentOS repo enablement (base repos only).
# Call hummingbird_prepare_dnf first on Hummingbird so Fedora-fallback glibc
# excludes are in ${DNF}.
install_rpm_pkgs() {
    local enable_repos=1
    if [[ "${1:-}" == "--no-repos" ]]; then
        enable_repos=0
        shift
    fi

    if ((${#@} == 0)); then
        return 0
    fi

    local -a versioned_pkgs=()
    local pkg
    for pkg in "$@"; do
        versioned_pkgs+=("$(_pkg_ver "$pkg")")
    done

    if ((enable_repos)); then
        case "$ID" in
            centos)
                _enable_centos_repos
                ;;
            fedora|hummingbird)
                ;;
            *)
                echo >&2 "OS $ID not supported by install_rpm_pkgs"
                exit 1
                ;;
        esac
    fi

    # shellcheck disable=SC2086
    ${DNF} -y install "${versioned_pkgs[@]}"
    # shellcheck disable=SC2086
    ${DNF} clean all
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

#
# Hummingbird OS helpers
#
# Hummingbird's own RPM repository does not yet ship every package OCUDU needs
# (e.g. fftw-devel, yaml-cpp-devel, mbedtls-devel, jsoncpp, rhash). Enable a
# low-priority Fedora fallback repository so dnf can satisfy those gaps while
# still preferring Hummingbird packages for the system toolchain.
#
# Fedora packages must not replace Hummingbird glibc: binaries linked against
# GLIBC_2.43 (Fedora 44) fail at runtime on Hummingbird (glibc 2.42).
#
# Override the fallback release/arch when needed:
#   HUMMINGBIRD_FEDORA_FALLBACK_VERSION (default: 44)
#   HUMMINGBIRD_FEDORA_FALLBACK_ARCH     (default: uname -m)
#

hummingbird_enable_fedora_repos() {
    local repo_file="/etc/yum.repos.d/hummingbird-fedora-fallback.repo"
    local fedora_version="${HUMMINGBIRD_FEDORA_FALLBACK_VERSION:-44}"
    local arch="${HUMMINGBIRD_FEDORA_FALLBACK_ARCH:-$(uname -m)}"

    if [[ -f "${repo_file}" ]]; then
        return 0
    fi

    cat > "${repo_file}" <<EOF
[hummingbird-fedora-fallback]
name=Fedora ${fedora_version} - ${arch} (Hummingbird fallback)
baseurl=https://dl.fedoraproject.org/pub/fedora/linux/releases/${fedora_version}/Everything/${arch}/os/
enabled=1
gpgcheck=0
priority=20
EOF

    # shellcheck disable=SC2086
    ${DNF} makecache -y
}

hummingbird_prepare_dnf() {
    # Exclude Fedora glibc RPMs only; do not use glibc* — that blocks Hummingbird glibc-devel.
    # install_rpm_pkgs / ${DNF} -y install pick these up via word-splitting of ${DNF}.
    DNF='dnf --exclude=glibc --exclude=glibc-common --exclude=glibc-minimal-langpack'
}

# Hummingbird boost-devel Requires boost-numpy3 -> python3-numpy (Fedora-only),
# which in turn Requires GLIBC_2.43. Install runtime Boost from Hummingbird and
# boost-devel with --nodeps so headers/libs are available without upgrading glibc.
hummingbird_install_boost_devel() {
    local rpm_dir arch

    arch="$(uname -m)"
    rpm_dir="$(mktemp -d)"

    # shellcheck disable=SC2086
    ${DNF} -y install \
        --exclude="boost-numpy3*" \
        --exclude="python3-numpy*" \
        boost boost-program-options boost-thread boost-filesystem boost-chrono \
        boost-container boost-date-time boost-serialization boost-atomic

    # shellcheck disable=SC2086
    ${DNF} download --destdir="${rpm_dir}" --disablerepo="hummingbird-fedora-fallback" boost-devel
    rpm -ivh --nodeps --nosignature "${rpm_dir}/boost-devel-"*."${arch}.rpm"
    rm -rf "${rpm_dir}"
}
