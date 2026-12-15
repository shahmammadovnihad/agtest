# agtest

A small network test for the terminal, written in C.

It shows your local IP, latency, jitter, failed connections and download/upload speed.

## Build (Alpine / Acode terminal)

    apk add build-base curl-dev
    make
    ./ag

## Notes

- Uses speed.cloudflare.com, so your IP address is visible to Cloudflare.
- Each run uses about 15 MB of data.
- Speed is measured over a single connection and may read lower than other tools.

## License

MIT
