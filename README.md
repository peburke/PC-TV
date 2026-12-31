# PC TV

A native Windows viewer and recorder for USB capture adapters, webcams and virtual cameras. Watch a live feed, pair it with a separate sound input, or record the original resolution or an RTX-enhanced 1440p version.

## Build on Windows x64

1. Install Visual Studio 2019 Build Tools with the C++ desktop workload and a Windows SDK. The command files use the default Build Tools 2019 path. For another installation, adjust the vcvars64.bat path in both command files.
2. Review the [NVIDIA NGX SDK terms and source](https://github.com/NVIDIA/DLSS/tree/9981c6350dc58c0ce21f024fd65e31e851c31689). Run the following in PowerShell from the project folder. The setup script downloads four pinned files directly from NVIDIA and checks their SHA-256 hashes.
3. Close any running copy before rebuilding.

```powershell
.\setup-ngx.ps1
.\build.cmd
& '.\PC TV.exe'
```

For MP4 recording, install FFmpeg with AAC and NVIDIA H.264 encoding support. PC TV currently looks for the WinGet link at `%LOCALAPPDATA%\Microsoft\WinGet\Links\ffmpeg.exe`. MKV works without FFmpeg. RTX enhancement needs a compatible NVIDIA GPU, driver and installed VSR runtime. NVENC is required for RTX recording and recording non-MJPEG inputs.

## Watch and record

Choose a camera under **Input**. Choose the resolution and requested frame rate under **Format**, then select **Video Quality**. Each source remembers its own settings. **Audio** lets you choose an independent input and exclude audio from recordings. New microphones start muted for monitoring. Speaker mute and volume do not change recorded audio.

| Control | Action |
| --- | --- |
| F11 or double-click | Toggle full screen |
| Esc | Leave full screen |
| Mouse wheel or up/down arrows | Adjust viewer volume |
| M | Mute or unmute monitoring |
| R | Record at source resolution or stop recording |
| Shift+R | Record 2560 x 1440 with the selected RTX level |

Both recording buttons open Save As with MP4 and MKV choices. Stop recording before switching devices or opening the finished file.

See [video quality and compatibility](VIDEO-QUALITY.md) for renderer fallbacks, capture formats and GPU tests. Driver support varies. The frame rate in the title bar is measured preview throughput.

## Dependencies

The NVIDIA NGX SDK files, compiled programs and recordings are excluded from version control. The NVENC interface header retains NVIDIA's license notice. The application icon is a supplied project asset. No additional redistribution rights are granted for third-party materials.

## License

PC TV's original source code and documentation are released under [The Unlicense](LICENSE). The supplied TV icon and third-party components are excluded from this dedication. The [NVENC header](nvEncodeAPI.h) retains its own license, and the separately downloaded NGX SDK remains subject to NVIDIA's terms.
