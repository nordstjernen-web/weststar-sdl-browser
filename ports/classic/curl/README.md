# Classic curl

Include `curl.cmake` after `tls/tls.cmake` in a RetroPPC project with
`WESTSTAR_MACSDK` set to the prepared Open Transport SDK. Link
`weststar_curl`. Use the normal curl headers and pass the compiled roots
from `ca_bundle.h` through `CURLOPT_CAINFO_BLOB`. Provide a private
`Weststar.seed` alongside the application. After joining all network workers
and cleaning up curl, call `ws_curl_shutdown()` from `<ws_curl.h>`.

The socket adapter is for cooperative Thread Manager workers. It reserves
16 descriptors for curl multi handles (including easy handles' internal
multi handles), with the remaining descriptors for outbound IPv4 TCP.
Opening endpoints and binding are synchronous. DNS waits up to 12 seconds
for an asynchronous Open Transport reply and yields to other workers.
Connect, send and receive use nonblocking endpoints. `select` yields while waiting.
The adapter has no incoming sockets, IPv6, FTP or HTTP/2 support.

## Guest test

1. Configure the browser as in the parent directory, adding the following
   settings. Choose test URLs returning a nonempty 200 response without
   redirects. Use an HTTPS host covered by the configured CA bundle.

   ```sh
   cmake -S ports/classic -B "$TEST_BUILD" -DWESTSTAR_BROWSER=ON \
     -DWESTSTAR_CURL_TEST=ON -DWESTSTAR_HTTP_TEST_URL=http://10.0.2.2:18793/ \
     -DWESTSTAR_HTTPS_TEST_URL=https://example.com/
   cmake --build "$TEST_BUILD" --target CurlProbe_APPL
   ```

2. In a separate terminal serve an empty directory containing only a
   short, public index.html.

   ```sh
   python3 -m http.server 18793 --bind 127.0.0.1 --directory "$PUBLIC_TEST_DIR"
   ```

3. From the Weststar root, set `CLASSICPOSIX` and `TEST_BUILD` to
   absolute paths and use a fresh private directory for each guest.

   ```sh
   umask 077
   trial=$(mktemp -d)
   python3 ports/classic/tls/seed.py "$trial/Weststar.seed"
   cd "$CLASSICPOSIX"
   . ./env.sh
   tests/run-guest --net --mem 512 --timeout 430 "$TEST_BUILD/CurlProbe.bin" \
       "$trial/result" "$trial/Weststar.seed"
   cat "$trial/result/curl.log"
   test "$(cat "$trial/result/probe.status")" = 0
   ```

Status 1 indicates initialization or wakeup failure. Bit 2 indicates an
HTTP easy transfer failure and bit 4 indicates an HTTPS multi transfer
failure. Missing status is a failure. Keep the guest files private and
discard both seed copies after testing.
