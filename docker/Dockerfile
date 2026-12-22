# syntax=docker/dockerfile:1

# ---------- builder ----------
FROM ubuntu:24.04 AS builder

ARG P2P_BUILD_COMMIT=unknown
ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build pkg-config ca-certificates git \
        libpqxx-dev libspdlog-dev libssl-dev zlib1g-dev \
        libboost-system-dev libcurl4-openssl-dev \
    && rm -rf /var/lib/apt/lists/*

# cpp-httplib опционален: если пакета нет в репозитории, CMake подтянет его
# через FetchContent (см. cmake/Dependencies.cmake).
RUN apt-get update \
    && (apt-get install -y --no-install-recommends libcpp-httplib-dev \
        || echo "libcpp-httplib-dev недоступен — CMake скачает cpp-httplib") \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt CMakePresets.json ./
COPY cmake ./cmake
COPY include ./include
COPY src ./src
COPY migrations ./migrations

RUN cmake -S . -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DP2P_BUILD_TESTS=OFF \
        -DP2P_GIT_COMMIT="${P2P_BUILD_COMMIT}" \
    && cmake --build build --parallel "$(nproc)"

# ---------- runtime ----------
FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

# Только runtime-библиотеки. Имена версионированных пакетов в разных релизах Ubuntu
# отличаются, поэтому пробуем известные варианты по очереди и падаем, если ни один не подошёл.
RUN set -eux; \
    apt-get update; \
    install_first() { \
        for pkg in "$@"; do \
            if apt-get install -y --no-install-recommends "$pkg"; then return 0; fi; \
        done; \
        echo "none of: $* could be installed" >&2; \
        return 1; \
    }; \
    install_first libpqxx-7.9 libpqxx-7.8 libpqxx-7.7; \
    install_first libspdlog1.12 libspdlog1.11 libspdlog1; \
    install_first libfmt9 libfmt8; \
    install_first libssl3t64 libssl3 libcrypto3; \
    install_first libboost-system1.83.0 libboost-system1.74.0 libboost-system1.71.0; \
    apt-get install -y --no-install-recommends ca-certificates curl; \
    rm -rf /var/lib/apt/lists/*; \
    useradd --system --create-home --uid 10001 --shell /usr/sbin/nologin p2p

WORKDIR /app

COPY --from=builder /src/build/p2p-bot /src/build/p2p-migrate /app/bin/
COPY --from=builder /src/migrations /app/migrations
COPY docker/entrypoint.sh /app/entrypoint.sh

RUN chmod 0755 /app/entrypoint.sh /app/bin/p2p-bot /app/bin/p2p-migrate \
    && chown -R p2p:p2p /app

# Контроль качества образа: ни компилятора, ни -dev пакетов, ни висящих зависимостей.
# Эти же проверки повторяются в CI (см. .github/workflows/ci.yml).
RUN set -eu; \
    if dpkg-query -W -f='${Package}\n' | grep -qE '(^|-)dev$'; then \
        echo "ERROR: runtime image contains -dev packages" >&2; \
        dpkg-query -W -f='${Package}\n' | grep -E '(^|-)dev$' >&2; \
        exit 1; \
    fi; \
    if command -v g++ >/dev/null 2>&1 || command -v cmake >/dev/null 2>&1; then \
        echo "ERROR: runtime image contains a compiler or build system" >&2; \
        exit 1; \
    fi; \
    if ldd /app/bin/p2p-bot /app/bin/p2p-migrate | grep -q 'not found'; then \
        echo "ERROR: missing shared libraries" >&2; \
        ldd /app/bin/p2p-bot /app/bin/p2p-migrate | grep 'not found' >&2; \
        exit 1; \
    fi

USER p2p
ENV MIGRATIONS_DIR=/app/migrations
EXPOSE 8080

ENTRYPOINT ["/app/entrypoint.sh"]
CMD ["/app/bin/p2p-bot"]
