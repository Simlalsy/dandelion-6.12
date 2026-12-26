# T171 capture client — offline verification results

> **Public archival copy (2026-12-25).** These are historical mock-server results, not hardware captures. The mentioned test log and generated PNG fixtures are not redistributed; the local link is shown as a code reference. Lab absolute paths are provenance only.

**Status:** implemented and passed offline loopback tests. **Not run against the phone, vendor server, COM/USB, or real tunnel.** Hardware orientation and R/B ordering therefore remain unknown.

## Final test run

Environment: Windows, Python 3.12.10, Pillow 13.0.0 (oracle only).

```text
Ran 16 tests in 2.734s
OK
```

Full output is in `results/test-log.txt`. Tests were run from this directory as `python -m unittest -v test_client.py`; generated PNGs were checked twice—by an independent CRC/zlib/scanline decoder built into the tests, and by Pillow decoding to RGB—then compared byte-for-byte with expected RGB. The expected RGB was composed independently of the client.

## Coverage

- Wire-level assertions: RFB 3.8 greeting, None selected from multiple methods, shared ClientInit=1, exact 20-byte SetPixelFormat for RGBA and BGRA, SetEncodings exactly `(0,)`, full non-incremental request, server name decoding. The mock advertises a different initial RGB565 format to ensure the client does not assume it.
- Full-screen: 37×23 RGBA and 31×19 BGRA small captures with deliberately non-zero padding, plus real expected geometry **720×1600** in both wire orders, 1,152,000 covered pixels, 4,608,000 Raw payload bytes, one complete rectangle, exact RGB PNGs.
- Fragmentation: greeting, security list/result, ServerInit, name, update headers and Raw pixels sent in chunks as small as one byte, including splits inside rows and 4-byte pixels. The client consumed exactly the bytes sent.
- Updates/rectangles: multiple FramebufferUpdate messages, four Raw rectangles with gaps and an overlap (last writer wins), empty updates, out-of-order rectangles, clipped right/bottom and fully outside Raw rectangles, zero-width/zero-height Raw rectangles. Coverage is only complete once all pixels arrive.
- Asynchronous protocol traffic: Bell, SetColourMapEntries, ServerCutText with binary bytes and an empty update interleaved between partial updates; an update sent before the server read the client request was also decoded.
- Pseudo-rectangles: `DesktopSize` carrying a different size did not resize the image; `PointerPos` was ignored; a `Cursor` with pixel data and bitmask was drained without drawing; `LastRect` terminated an update advertised with a much larger rect count, after which the next update parsed correctly.
- Failure paths: malformed greeting, RFB 3.7, refusal reason, no None method, None-auth failure reason, empty framebuffer, unsupported CopyRect/RRE/XCursor pseudo rectangles, unknown top-level message. Fail-closed errors produced no output.
- Timeout/EOF: short timeout without output and with opt-in black-filled partial PNG; EOF mid-update preserves an existing destination unless `--save-partial` is explicitly used. CLI success and timeout paths were run as separate processes; the standalone mock script was also run in its own process.

## Artifacts

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| `results/fullscreen_720x1600_rgba.png` | 1,256,485 | `DAA816A7DC12975ABFAAAA905881035B6966AF785C9AF40453D0151292E06D2C` |
| `results/fullscreen_720x1600_bgra.png` | 1,256,485 | `DAA816A7DC12975ABFAAAA905881035B6966AF785C9AF40453D0151292E06D2C` |
| `results/cli_capture_bgra.png` | 1,163 | `748BDE3F4C6C5B174817F4FBDFE73DD89D6839B46487F15E8F64E7573E38E5BF` |
| `results/standalone_mock_demo.png` | 7,534 | `8871888DC5FB2DEECD275E7B92A899A1F2C37BF9FCBFB381ECFF44AFCD569883` |
| `results/partial_timeout.png` | 197 | `5CB58977567D95EE231C4DC7D8304420BFD8CC405DEC0976AB72B9B30501B856` |
| `results/test-log.txt` | 2,777 | `7CED785AE88F611EAC647099BE9285B0748E711707D4FC326CE1618467C1521C` |

The two 720×1600 PNG hashes match because both wire layouts encode the same mock RGB gradient; the tests separately assert that one request used R,G,B wire bytes and the other B,G,R wire bytes, with different non-zero padding.

Final source hashes:

- `client.py`: `C96D7C4EBE7EB200F4111D76768F5097290155F820D8BCE543F1AB3D1D621D23`
- `mock_rfb_server.py`: `060F9C351BFF9C7A76135502625C1C832A842CC2B0C653A25DE98E0908649C08`
- `test_client.py`: `1A9EF12BFC1D832BC83CF41DD2AA376D089EF954FAB517C34CB3843DCFD34A19`

## Scope

All files created or changed are under `F:\9a\work\t171-vnc-capture`. The client uses only Python stdlib sockets/struct/zlib; Pillow is used only to cross-check PNGs. Mocks bind `127.0.0.1` ephemeral ports. Tests do not perform capture against a real RFB server and do not validate the vendor shim or transport speed. The PNGs are **mock fixture images**, not screenshots of the device.
