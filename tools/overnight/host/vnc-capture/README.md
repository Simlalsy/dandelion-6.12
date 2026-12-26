# T171 RFB 3.8 Raw capture client

Host-side, loopback-only capture client for the existing VNC tunnel. It is ready to run after the display shim is deployed; it was exercised only against a local mock RFB server.

## Run

From this directory, with the existing proxy listening on its default `127.0.0.1:5901`:

```powershell
python client.py --port 5901 --out screenshot.png --timeout 600
```

Use the actual proxy `--listen` port. `--timeout` is the **overall** wall-clock budget in seconds, including connect, handshake and all pixel transfer; it is not an idle timeout. A 720×1600 Raw frame carries 4,608,000 pixel bytes over the slow tunnel, so a generous budget may be needed. Success prints `CAPTURE_OK ...` and exits 0 only after every pixel advertised in `ServerInit` has been covered.

Optional switches:

- `--pixel-format bgra` asks the server for B,G,R,pad wire bytes; default `rgba` asks for R,G,B,pad. This is the knob for a red/blue-channel mismatch. The fourth byte is padding, not alpha, and is ignored.
- `--save-partial` is emergency diagnostics only: on timeout, EOF or protocol failure it writes pixels received so far, with uncovered pixels black, and the command still exits nonzero. Without it, failure does not create or replace the destination. Writes are atomic.
- `--host` accepts only loopback IP literals; default `127.0.0.1`.

A capture is complete when Raw rectangles, in any order or split over any number of `FramebufferUpdate` messages, cover the framebuffer. Overlapping pixels use last-writer-wins.

## Protocol behavior

The client performs RFB 3.8 version/None-auth negotiation, sends `ClientInit` shared=1, `SetPixelFormat` (32 bpp, depth 24, truecolour, 8-bit channels), `SetEncodings` containing **only Raw=0**, and one full non-incremental request. It reads the socket as a byte stream, so arbitrary TCP splits and partial reads are safe. It consumes top-level `SetColourMapEntries`, `Bell` and `ServerCutText` without treating them as pixels.

Pseudo-rectangles are never drawn or interpreted as pixels: `LastRect` ends that update early, `DesktopSize` is ignored (the initial geometry is retained), `PointerPos` has no payload, and `Cursor` pixel/mask payload is fully drained. Unsupported data encodings and unknown pseudo-encodings raise `RFBProtocolError` rather than guessing their length and desynchronising. Raw rectangles extending past the framebuffer have their in-bounds portion kept and the full payload consumed; zero-area Raw rectangles are harmless.

## Offline verification

```powershell
python -m unittest -v test_client.py
```

This uses loopback sockets only. `mock_rfb_server.py` is the mock peer and can also serve a demo: `python mock_rfb_server.py --port 5911`, then run the client with `--port 5911`. Pillow is a test oracle only; `client.py` uses only Python's standard library, including its own zlib PNG encoder.

## Hardware caveats

No phone, COM port, USB device, GitHub, existing t168 file or t170 file was touched. Orientation and red/blue ordering remain **unverified on hardware** until a real capture is compared with the vendor output or `screencap`. This client neither rotates/flips the image nor auto-detects color order; it saves the server's geometry (expected 720×1600 portrait) and requested channel layout verbatim. If the vendor resizes the desktop during a capture, this fixed-geometry client will not follow it.
