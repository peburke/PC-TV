# PC TV video quality

Use Video Quality in windowed mode. Press F11 to switch back from full screen. PC TV reopens the last selected device when available. Each source has its own format, quality, audio input, volume, mute setting, recording audio preference and file type under HKCU\Software\PCTVViewer\Sources.

## Sources and sound

- Input selects a DirectShow device. Refresh devices rescans cameras and audio inputs.
- Format groups the driver's pixel formats and requested frame rates by resolution. Automatic favors 1080p MJPEG when available. Actual frame rates can vary with lighting and driver settings. A check marks the selection. The title shows the measured preview rate.
- Audio selects an independent input. New sources start with No audio except for the existing USB capture adapter pairing. A newly selected microphone starts with monitoring muted to avoid feedback. Press M to monitor it.
- Clear Include audio in recordings to keep listening while saving silent video. Mute only silences the speakers. Choose No audio to disconnect audio entirely.
- Stop recording before changing source, format or audio input. If an input is missing at startup, choose another from Input.

## Video Quality

- Original uses linear scaling with no extra sharpening.
- GPU Enhanced adds a mild sharpening pass.
- RTX Low, Medium, High and Ultra request NVIDIA VSR levels 1 through 4. High is the initial setting. The preview targets the current monitor while preserving aspect ratio, then scales to the window. The title shows the processing size and presentation rate.

## Recording

Choose Record (R) for source resolution without display enhancements. MKV preserves JPEG frames for MJPEG inputs. Other inputs use H.264 via NVENC. Choose Record RTX 1440p (Shift+R) after selecting RTX Low, Medium, High or Ultra for a 2560 x 1440 H.264 recording with optional audio. Both open Save As with MP4 and MKV options. PC TV remembers your last choice. A typed .mp4 or .mkv extension determines the format. Use Stop recording or R to finish.

The RTX path locks the current quality and uses the NVIDIA hardware encoder before window scaling or overlays. It continues when minimized. Its frame rate follows the processed frames and can vary with load. Monitor volume and mute do not affect recorded audio.

MP4 records H.264 video and optional AAC using the local FFmpeg installation at %LOCALAPPDATA%\Microsoft\WinGet\Links\ffmpeg.exe. It encodes original MJPEG using NVENC and copies the already encoded RTX video. Stop recording before opening the file. A temporary file in the selected folder is renamed when finalization succeeds. MKV keeps the original audio and does not require FFmpeg.

## Compatibility

The NVENC interface header is from FFmpeg nv-codec-headers n12.2.72.0 and retains its license notice. The encoder uses the Windows NVIDIA driver. All sources try Direct3D first. If NGX is unavailable the title reports the GPU Enhanced fallback. If the Direct3D 11 graph cannot start the app retries with VMR9 and disables the quality and recording controls. Try another format to restore them.

## Building and checking

Run build.cmd with the app closed. The build uses the existing Visual Studio 2019 x64 build tools and Windows SDK. Run probe.cmd followed by probe.exe to exercise NGX with a synthetic pattern. Each level should return 1 (success), with changed pixels between different levels and identical results when level 4 repeats.

NVIDIA NGX headers and x64 static library in ngx are from https://github.com/NVIDIA/DLSS (include and lib/Windows_x86_64/x64). Keep the NVIDIA license terms in mind before redistribution. The VSR implementation is loaded by NVIDIA NGX from the local driver installation. The common NGX header calls the VSR feature slot Reserved16. This mapping and the VSR parameters were tested on driver 621.24 with VSR 1.6.0 and may need rechecking after driver changes.


