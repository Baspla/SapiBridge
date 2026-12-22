# SapiBridge

**Give your Windows reader a local AI voice.** SapiBridge turns speakers from speech.cpp models into Windows SAPI5 voices. If your favorite PDF or ebook reader supports SAPI5, you can keep reading in the same app and choose a new voice from its usual menu.

Download a model once, preview a few speakers with your own text, then add the one you like to Windows. Speech runs offline on your PC, so the text you read stays on the device. The installer includes the runtime and both 32-bit and 64-bit adapters. You don’t need a separate server or a subscription.

**[Download SapiBridge 0.3.0 for Windows x64](https://github.com/Baspla/SapiBridge/releases/download/v0.3.0/SapiBridge-Setup-x64.msi)** · [Release notes and checksum](https://github.com/Baspla/SapiBridge/releases/tag/v0.3.0) · [Build from source](#build-from-source)

Requires Windows 10 or 11 x64. Apps that only offer OneCore voices won’t list SapiBridge voices. The optional [external HTTP engine](#optional-external-http-backend) sends text to the endpoint you configure.

## Before you install

**Hardware requirements.** Local speech synthesis needs spare CPU capacity and enough free memory for the model, its working data, Windows and your other applications. The download size alone does not tell you how much RAM or GPU memory you need. Integrated graphics may share system RAM. If resources are tight, speech can start slowly, fall behind real time or fail, and other apps may become less responsive. At startup, Manager shows a warning below the toolbar on PCs with 8 GiB of RAM or less, less than 3 GiB available, or four or fewer logical processors. This is a rough guide. Check **PC Specs**, try a smaller model variant and use **Preview** with your usual apps open.

**Warranty and liability.** SapiBridge is provided “as is,” without warranties of any kind. Use it at your own risk. To the fullest extent permitted by applicable law, the authors and contributors accept no liability for loss or damage arising from the use of, or inability to use, SapiBridge, including data loss, system disruption or incorrect speech output.

**AI disclosure.** The project used GPT-6.3 Astra to assist with development and documentation. AI-assisted code and documentation can contain errors. The model you select in Manager generates the speech you hear and may mispronounce or omit words. Verify important information against the original text.

## Install and choose a model

1. On Windows 10 or 11 x64, run the **SapiBridge-Setup-x64.msi** for this version. This development build is unsigned. Close readers and Manager first. To upgrade from the 0.2.0 MSI, run the new MSI directly. Uninstalling first deletes managed models and profiles. Remove earlier manual script registrations before installing. Upgrading from 0.1 replaces the bundled voices and weights. Choose your voices again in Manager.
2. Leave **Open SapiBridge Manager** checked on the last page and click **Finish**, or open Manager from Start. Browse without elevation. Windows asks for administrator permission to download or delete a shared model and to add or remove a voice. Declining a prompt cancels the operation.
3. Choose a synthesis model and a file variant. Check the languages and size in MiB. Different variants of a model use different amounts of disk space and memory.
4. Click **Download**. The first download needs internet access to Hugging Face. The bundled speech.cpp runtime checks the file against its catalog. If interrupted, select the same variant and choose **Resume**. The saved byte count, remaining size and average speed come from the partial file. The MSI includes no model weights.
5. Choose a speaker and language, keep the suggested `SapiBridge - model - speaker (language)` name or type your own and click **Add to Windows**. New Qwen3 TTS voices start with **Natural** (temperature 0.6). Choose **Model defaults** to use the original model settings. Existing voices are unchanged. Where supported, **More consistent** and **More expressive** scale the default temperature to 80% and 110% respectively. Pick a **Model option** to adjust its value. Use a decimal point for fractions. **Reset** clears all overrides. Selecting a different model or file resets the settings. Type a short phrase in **Preview text** or leave it blank for a localized example. Choose **Preview** to hear the current settings without registration. **Stop** cancels generation or playback. Preview uses the local model in a temporary process and may take time on a CPU. Additional voices can share the same model file.
6. Reopen any reader that was already running. Choose the new name in its SAPI5 voice settings and start reading aloud. Manager can be closed.

Speech runs offline after download. Managed speech allows up to ten minutes per request by default on slow hardware. Explicit timeout settings take precedence. The first request loads the selected model in a shared helper process. Requests in a login session queue, and switching models replaces the loaded worker to limit memory use. The worker exits after five idle minutes. Synchronous SAPI calls still wait for speech. No permanent service is required.

**PC Specs** reports CPU, graphics devices and memory. Integrated graphics can share system memory. Language recommendations and default variants come from the catalog. **Source** opens the model repository. **Windows Settings** opens the classic Control Panel’s Text to Speech properties. Classic SAPI5 applications can have their own voice lists.

**Check for updates** requests the latest stable SapiBridge release from GitHub on demand. The check is anonymous. If the repository is private, open the offered release page and sign in to check manually. No update is installed automatically. The bundled speech.cpp runtime stays pinned.

The model list comes from the bundled speech.cpp release. Availability of a model in the catalog does not guarantee hardware compatibility. Some models need extra reference voices or other inputs that Manager cannot yet supply. Check the model's license before use.

## Remove voices, models or SapiBridge

**Remove voice** removes the selected Windows registration in both registry views. To free disk space, remove all voices using a file, select its model and variant, then click **Delete file**. Let the worker exit if the file is in use.

To uninstall, close Manager and applications using the voices and open **Settings → Apps → Installed apps → SapiBridge → Uninstall**. Uninstall removes Manager-created voices and downloaded models. Existing external speech.cpp installations and their caches are separate.

### SapiBridge Cleanup (optional)

Select **Open Cleanup** next to **Windows voices** in Manager to inspect classic SAPI5 registrations. A scan reads registry metadata without loading third-party engines. It identifies missing COM registrations. It cannot prove audio quality or detect every broken installation. Windows voices, SapiBridge entries and uncertain cases are protected. Prefer the original vendor's uninstaller when available.

To remove an abandoned entry, restart the utility as administrator for HKLM, select one flagged token, check its name and registry view, then choose **Back up and remove selected voice** and confirm. This removes only that token and its attributes. It leaves files and shared COM classes alone. For shared HKCU tokens the tool checks both class views. Administrator credentials for a different account change which user's HKCU and backups you see.

**Open backups** shows the exported files under `%LOCALAPPDATA%\SapiBridge\Voice Backups`. Treat backups as private. To restore a trusted export, run `reg.exe import "full-path-to-backup.reg" /reg:64` in the same account. Use `/reg:32` for files marked HKLM-32. Restoring HKLM requires administrator rights. If your reader is open, close and reopen it to refresh its voice list.

## Developer guide

Use Windows 10 or 11 x64. Extract the Windows archive to a permanent directory or build from source. Run the following in PowerShell from that directory. The scripts register files **in place**. Keep the DLL, configuration and scripts at stable paths. For machine registration use an administrator-controlled directory such as Program Files, including the configuration. Any process loading this voice executes the DLL and sends spoken text to the configured endpoint.

### Build from source

In Visual Studio Installer select Build Tools 2019 (16.11) or 2022, **Desktop development with C++**, the x86/x64 MSVC toolset, a Windows 10 or 11 SDK and C++ CMake tools for Windows. No IDE is needed. The first configure downloads the single nlohmann/json 3.11.3 header over HTTPS and checks its SHA-256. Release builds statically link the C++ runtime.

Use a regular, non-elevated PowerShell 7 session (`pwsh`) to match the Windows workflow. On a fresh machine, install PowerShell 7 separately if only Windows PowerShell is available. If local scripts are blocked, run `Set-ExecutionPolicy -Scope Process RemoteSigned` in that session. Run these commands from the repository root with no existing per-user SapiBridge registration.

```powershell
./scripts/build.ps1 x64-debug
./scripts/test.ps1 x64 Debug
```

For both release builds and the developer archive, run the following commands.

```powershell
./scripts/build.ps1 x64-release
./scripts/build.ps1 x86-release
./scripts/package.ps1
```

The small `build/SapiBridge-windows.zip` contains the adapter and developer utilities for external endpoints. For development run `./scripts/build.ps1` for x64 Debug. The four CMake presets target VS 2019. The wrapper finds Build Tools via vswhere and overrides the generator for newer installations. In VS Code Ctrl+Shift+B runs the wrapper. Run **Install test voice** explicitly, then F5 to debug the host and DLL. Close hosts before rebuilding.

### Build the SapiBridge installer

After both release builds, run `./scripts/installer.ps1`. Build-time downloads include portable WiX 3.14.1 and the Windows x64 speech.cpp 0.20.0 archive. The script verifies pinned SHA-256 values. No WiX or speech.cpp installation is required on the target machine. The separate cleanup utility builds at `build/x64-release/Release/SapiBridge Cleanup.exe`.

For the legacy Qwen test fixture only, run `$stage = ./scripts/package.ps1 -Offline -StageOnly` then `./scripts/test-offline.ps1 -Package $stage` on a clean user profile. The test temporarily edits the staged idle timeout and HKCU entries. The optional elevated `tests/installer.ps1 -ModelFile <Qwen-Q8_0.gguf> [-JapaneseFile <Irodori-Q4_K.gguf>]` installs the actual MSI, checks enumeration and speech in both views and uninstalls it. Use only with explicit permission on a clean test machine. See [the roadmap](docs/ROADMAP.md).

Test profiles in [voices.managed.json](config/voices.managed.json) use `backend: managed`, a fixture model key and 24 kHz PCM. Manager profiles use the chosen model and file type with the sample rate from speech.cpp metadata. They have no endpoint. The worker uses [speech.cpp protocol 4](https://github.com/nyosegawa/speech.cpp/blob/v0.20.0/docs/worker.md). JSON protocol processing and base64 decoding happen in the helper. The adapter receives bounded PCM frames.

### Check the engine without a server

```powershell
./scripts/voices.ps1 install -Mode Release
./build/x64-release/Release/host.exe  # use ./x64/host.exe from the archive
./scripts/voices.ps1 uninstall
```

Expect a 400 ms, 440 Hz tone through SAPI. The host opens the per-user token directly. On the development machine, default `SpVoice.GetVoices()` enumeration only exposed machine voices. If your application uses this enumeration, follow the machine installation below.

### Optional external HTTP backend

Skip this section when using the MSI. The original OpenAI-compatible HTTP adapter remains available for users managing their own backend. The example uses port 8080 only when you explicitly start that external server.

Start your backend separately. Here is the tested speech.cpp 0.20.0 invocation for the cached Qwen3 0.6B CustomVoice model.

```powershell
speech serve qwen3-tts-0.6b --port 8080 --seed 42 --temperature 0.6 --top-k 20 --code-predictor-temperature 0.6 --code-predictor-top-k 20
```

In a second terminal inspect `(Invoke-RestMethod http://127.0.0.1:8080/v1/models).data`. Check the model ID, voices, options and sample rate. Copy the example once and edit it as needed.

```powershell
Copy-Item config/voices.example.json config/voices.json
./scripts/voices.ps1 install -Mode Release -Config config/voices.json
./scripts/voices.ps1 list
$token = 'HKEY_CURRENT_USER\SOFTWARE\Microsoft\Speech\Voices\Tokens\SapiBridge-qwen3-ryan'
./build/x64-release/Release/host.exe $token "$pwd/ryan.wav" "Hello from SapiBridge."
```

For normal desktop voice menus open an **administrator PowerShell** in the protected installation directory and register the views you need. Avoid mixed per-user and machine registrations since per-user COM classes can shadow machine classes.

```powershell
./scripts/voices.ps1 install -Scope Machine -Mode Release -Arch x64 -Config config/voices.json
./scripts/voices.ps1 install -Scope Machine -Mode Release -Arch x86 -Config config/voices.json
```

Restart the application. Test using the corresponding PowerShell bitness.

```powershell
$tts = New-Object -ComObject SAPI.SpVoice
$tts.GetVoices() | ForEach-Object { $_.GetDescription() }
$voice = $tts.GetVoices() | Where-Object { $_.Id -like '*\SapiBridge-qwen3-ryan' } | Select-Object -First 1
if (!$voice) { throw 'Voice not registered in this view' }
$tts.Voice = $voice
$tts.Speak('Hello, this is a test.')
```

### Update and remove

Repeat install to update profiles. Add `-Sync` to remove stale profiles registered from that exact configuration path. Use the same scope and architecture for maintenance. HKCU token metadata may be shared between views, so keep IDs and settings consistent. The script tracks installations per architecture.

```powershell
./scripts/voices.ps1 list -Scope Machine -Arch x64
./scripts/voices.ps1 remove -Scope Machine -Arch x64 -Id qwen3-ryan
./scripts/voices.ps1 uninstall -Scope Machine -Arch x64
./scripts/voices.ps1 uninstall -Scope Machine -Arch x86
./scripts/voices.ps1 uninstall  # per-user x64
```

Uninstall removes owned tokens and the COM registration. Remove installation files separately after closing applications. No build registers a voice.

## External HTTP configuration reference

Use UTF-8 JSON with version 1 and a nonempty voices array. See [the working example](config/voices.example.json).

| Field | Meaning |
| --- | --- |
| id | Stable lowercase ASCII identifier, up to 64 characters, letters, digits, hyphens and underscores. Start with a letter or digit. The diagnostic ID test is reserved. |
| name, language, gender | Display name, Windows culture such as de-DE and SAPI gender. Backend language is independent. |
| endpoint, model, voice | Full HTTP(S) POST URL, backend model identifier and speaker. Use HTTPS for remote endpoints. |
| audio | format pcm (default) or wav. Both require mono signed 16-bit little-endian samples. sample_rate defaults to 24000 Hz. Set it to the real backend rate. |
| parameters | Extra JSON members merged at the request root. input, response_format, model and voice are reserved. Only set parameters your server accepts. |
| api_key_env | Optional name of an environment variable containing a bearer token in the **host process**. Restart the host after changes. Never put secrets in parameters, URLs or committed files. |
| timeout_ms, connect_timeout_ms | Per-request deadline and connection timeout, defaults 60000 and 3000 ms. Values range from 1 to 600000. |
| log_level | off, error or debug. OutputDebugString reports numeric HRESULTs, HTTP status and optionally first body byte latency. No text, credentials or telemetry. |
| map_rate | Defaults to false. Enable only if the backend supports speed. Maps SAPI rate to 2^(rate/10) on the next request. Mutually exclusive with explicit speed. |

Timeouts and log level can also be set under defaults. Other fields belong to individual voices. A new engine instance reloads its profile. Reinstall after metadata changes. Use trusted configuration only. The client uses direct WinHTTP connections, default TLS certificate checks, no redirects and no application retries.

## Tests and limits

Run `./scripts/test.ps1 x64 Debug` after building that configuration, using a clean user profile without SapiBridge registrations. Repeat with x86 or Release as needed. Tests use temporary HKCU entries, a loopback TCP mock, the native host, COM lifetime checks and SAPI file output. The invalid configuration rejection is intentional. If a render fails, check the reported SAPI call and HRESULT in the test output or the corresponding `build/mock-<arch>/*.wav.log` file.

The Windows workflow passes `-HostedRunner` on disposable GitHub-hosted runners. Elevated SAPI calls there returned access denied (`0x80070005`) with per-user registration. The workflow temporarily registers the test engine and tokens under HKLM and removes them in the cleanup step. Keep the default per-user scope for local tests.

The optional elevated `tests/machine.ps1` checks x64 enumeration using a Debug build and temporarily writes HKLM. Run it only on a clean test machine with administrator approval. To exercise a real MSI upgrade, pass `-PreviousMsi <path-to-0.2.0-msi>` to `tests/installer.ps1` along with the model fixture. It checks profile and model preservation, exercises synthesis and removes the test installation.

- When the voice is missing, check scope, process bitness and the registered file paths. A 32-bit process needs the x86 DLL.
- For silence, inspect the server log and enable debug logging under a native debugger. Confirm the endpoint returns binary PCM or a finite RIFF PCM WAV. JSON errors, unsupported media and mismatched WAV formats fail synthesis. Raw audio carries no sample-rate metadata.
- Long text uses punctuation and whitespace heuristics with a 2048 UTF-16 unit target limit. Basic silence, volume and cancellation are supported. Forward sentence skips are best effort before a block starts. Mid-block and backward skips report zero. Advanced SSML, explicit punctuation names, bookmark and word timing events, compressed audio, stereo and extensible WAV are outside this version.
- Releases are unsigned. The Windows workflow builds and tests both architectures and creates an archive as a CI artifact. It does not publish releases.
