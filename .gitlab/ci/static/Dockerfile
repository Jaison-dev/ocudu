# SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
# SPDX-License-Identifier: BSD-3-Clause-Open-MPI


ARG OS_VERSION=26.04

FROM python:3.13-slim AS reuse-builder

ENV PIP_NO_CACHE_DIR=1
RUN pip install pipx && \
    PIPX_HOME=/opt/pipx PIPX_BIN_DIR=/opt/pipx/bin pipx install "reuse<7"


FROM ubuntu:$OS_VERSION

ENV DEBIAN_FRONTEND=noninteractive
ENV TZ=Europe/Madrid

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
    clang-format \
    git \
    colordiff \
    apt-transport-https \
    ca-certificates \
    gawk \
    yamllint \
    file \
    pipx \
    && rm -f /usr/bin/pebble \
    && apt-get autoremove \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

COPY --from=reuse-builder /usr/local/bin/python3* /usr/local/bin/
COPY --from=reuse-builder /usr/local/lib/python3.13 /usr/local/lib/python3.13
COPY --from=reuse-builder /usr/local/lib/libpython3.13* /usr/local/lib/
COPY --from=reuse-builder /opt/pipx /opt/pipx
ENV PATH="/opt/pipx/bin:${PATH}"

ADD hex2lowercase.sh \
    include-guards-check.sh \
    is-pristine-repo.sh \
    run-clang-format-diff.sh \
    update_headers.sh \
    annotate_headers.sh \
    /usr/local/bin/
