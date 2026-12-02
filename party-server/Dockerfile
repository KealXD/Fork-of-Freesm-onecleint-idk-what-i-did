FROM docker.io/library/node:22-alpine

WORKDIR /app
COPY package.json ./
COPY src ./src

RUN mkdir -p /data && chown node:node /data
ENV NODE_ENV=production \
    PARTY_DATA_DIR=/data

USER node
# 8787: HTTP API + event stream (put HTTPS in front of it), 8788: world relay (raw TCP)
EXPOSE 8787 8788
VOLUME ["/data"]
HEALTHCHECK --interval=30s --timeout=5s CMD wget -qO- http://127.0.0.1:8787/healthz || exit 1

CMD ["node", "src/index.js"]
