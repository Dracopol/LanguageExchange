# Language Exchange

A mixed-reality prototype for two people learning each other's language, built in **Unreal Engine 5.8 with C++** for
**Meta Quest 3** (standalone). The headset recognises real objects through its camera and labels them in the room. A
remote partner sees the same view on a floating screen and can point at things in your room.

*Personal project, in progress.*

![The room headset's view: detected objects with labels, and the partner's blue pointer dot on the cup](Docs/Media/remote-view.jpg)

## What works

- **Object detection on the headset:** YOLO11 (pretrained on COCO) runs on the Quest 3's CPU a few times per second,
  on the passthrough camera image.
- **Labels in the room:** each object gets a frame and a name panel, placed using the camera pose at the moment the
  image was taken and smoothed over time so they don't flicker.
- **Pointing:** beams from hands (hand tracking) or controllers; the object you point at is highlighted.
- **Two headsets over local Wi-Fi:** one hosts and is found automatically. The host streams its camera to the partner,
  who sees it on a screen in a dark space and can point at objects in the host's real room.

## How it works

- **Detection pipeline:** passthrough camera (Meta's MRUK) → render target → GPU readback → YOLO11 on a worker
  thread → boxes turned into rays in the room.
- **ONNX Runtime for Android:** Unreal's NNE has no CPU runtime for Android in UE 5.8, so on the Quest the model runs on
  Microsoft's ONNX Runtime for Android (C API, XNNPACK), behind the same interface as NNE, which is still used on PC.
- **Multiplayer:** Unreal replication (listen server) and LAN discovery over UDP. The video is JPEG frames over UDP at
  about 8 frames per second. The partner's pointing is sent back with the frame number, so the host can rebuild the
  ray from that frame's camera pose.

## Measurements (Quest 3)

ONNX Runtime setups, YOLO11n at 640 px, detection every 0.25 s:

| ONNX Runtime | Time per run | Stale frames/s |
|---|---|---|
| CPU provider, 4 threads | 176 ms | 4.7 |
| XNNPACK, 4 threads | 160 ms | 3.2 |
| **XNNPACK, 2 threads (chosen)** | **165 ms** | **0.1** |
| CPU provider, 2 threads | 180 ms | 0.7 |

More threads take processor cores from rendering, so frames get dropped.

Model sizes (XNNPACK, 2 threads). The counts are frames out of 209 recorded headset-camera frames in which each object
was found with at least 60% confidence:

| Model | Time per run | Cup | Bottle | Monitor | Mouse |
|---|---|---|---|---|---|
| YOLO11n, 640 px | 164 ms | 31 | 38 | 31 | 14 |
| YOLO11n, 320 px | 50 ms | 36 | 28 | 30 | 1 |
| YOLO11s, 640 px | 435 ms | 51 | 53 | 83 | 9 |
| **YOLO11s, 320 px (chosen)** | **119 ms** | **49** | **51** | **65** | **2** |

YOLO11s at 320 px is close to 640 px on everyday objects at a quarter of the time. It loses small objects; the plan is
to detect on a zoomed-in crop around where the player points. The app holds 72 FPS while detecting.

## Not done yet

- The language game itself: the word list, showing the word in the partner's language, and the partner confirming it.
- Optional pronunciation check: the app scores the spoken word against the expected one (pronunciation assessment
  rather than plain speech-to-text), as extra help next to the partner's check.
- Depth sensing on the Quest build: object distances are measured with depth over Link, but the Quest build still uses
  size estimates (it needs one more permission).
- Two players in the same room: aligning both headsets with shared spatial anchors (parked).
- Playing over the internet, and voice chat (local Wi-Fi only for now).

## Building it

Unreal Engine 5.8 with the Android target platform, and the Meta XR plugin v209 (not included; copied into the
engine's `Plugins/Marketplace`). Details and the Quest build command are in `CLAUDE.md`.

## Third-party

ONNX Runtime 1.32.0 for Android (MIT, `Source/ThirdParty`). The YOLO11 models are from Ultralytics (AGPL-3.0), which is
fine for a prototype; a release would need another detector or a licence.
