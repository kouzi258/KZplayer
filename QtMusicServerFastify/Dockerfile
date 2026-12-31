# syntax=docker/dockerfile:1
FROM node:22-bookworm-slim AS dependencies
# Set DEBIAN_APT_MIRROR to a reachable Debian mirror host (no scheme, no path).
# Set NPM_REGISTRY to an npm-compatible registry mirror.
ARG DEBIAN_APT_MIRROR=deb.debian.org
ARG NPM_REGISTRY=https://registry.npmjs.org
ENV CI=true
WORKDIR /app
RUN if [ "$DEBIAN_APT_MIRROR" != "deb.debian.org" ]; then \
        for file in /etc/apt/sources.list /etc/apt/sources.list.d/debian.sources; do \
            if [ -f "$file" ]; then sed -i "s|deb.debian.org|$DEBIAN_APT_MIRROR|g" "$file"; fi; \
        done; \
    fi \
    && apt-get update && apt-get install -y --no-install-recommends python3 make g++ \
    && rm -rf /var/lib/apt/lists/* \
    && npm install --global pnpm@11.19.0 --registry="$NPM_REGISTRY"
COPY package.json pnpm-lock.yaml pnpm-workspace.yaml ./
RUN printf 'registry=%s\n' "$NPM_REGISTRY" > .npmrc \
    && pnpm install --frozen-lockfile

FROM dependencies AS build
COPY tsconfig.json ./
COPY src ./src
RUN pnpm build && pnpm prune --prod

FROM node:22-bookworm-slim AS runtime
ARG DEBIAN_APT_MIRROR=deb.debian.org
ENV NODE_ENV=production
WORKDIR /app
RUN if [ "$DEBIAN_APT_MIRROR" != "deb.debian.org" ]; then \
        for file in /etc/apt/sources.list /etc/apt/sources.list.d/debian.sources; do \
            if [ -f "$file" ]; then sed -i "s|deb.debian.org|$DEBIAN_APT_MIRROR|g" "$file"; fi; \
        done; \
    fi \
    && apt-get -o Acquire::Retries=3 update \
    && for attempt in 1 2 3; do \
        apt-get -o Acquire::Retries=3 install -y --no-install-recommends ca-certificates ffmpeg && break; \
        if [ "$attempt" = 3 ]; then exit 1; fi; \
        sleep $((attempt * 5)); \
        apt-get -o Acquire::Retries=3 update; \
    done \
    && rm -rf /var/lib/apt/lists/* \
    && mkdir -p /app/data/music && chown -R node:node /app/data
COPY --from=build --chown=node:node /app/node_modules ./node_modules
COPY --from=build --chown=node:node /app/dist ./dist
COPY --chown=node:node package.json ./
COPY --chown=node:node deployment/healthcheck.mjs deployment/admin-bridge.mjs deployment/admin-cli.mjs deployment/admin.mjs deployment/admin-proof.mjs deployment/admin-device.pub ./deployment/
USER node
RUN node --input-type=module -e "import Database from 'better-sqlite3'; const db = new Database(':memory:'); db.close(); await import('./dist/app.js');"
EXPOSE 9001
CMD ["node", "dist/main.js"]
