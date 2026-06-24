# SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
# SPDX-License-Identifier: BSD-3-Clause-Open-MPI

ARG ALPINE_VERSION=3.24
ARG SYFT_VERSION=v1.26.1
ARG GRYPE_VERSION=v0.88.0

FROM anchore/syft:${SYFT_VERSION} AS syft
FROM anchore/grype:${GRYPE_VERSION} AS grype

FROM alpine:${ALPINE_VERSION}

COPY --from=syft   /syft   /usr/local/bin/syft
COPY --from=grype  /grype  /usr/local/bin/grype

RUN apk add --no-cache ca-certificates python3 && \
    update-ca-certificates && \
    syft version && \
    grype version
