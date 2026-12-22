# SapiBridge Desktop roadmap

A clean Windows 10/11 x64 computer should be able to install SapiBridge, preview a voice and select it from a SAPI5 application. Users should never have to install speech.cpp, configure a server or edit JSON. Keep the smaller external HTTP engine available separately.

## v0.3 scope and acceptance criteria

A new user should be able to choose a model, configure a voice and find it in Windows without writing JSON. Existing users should be able to upgrade without downloading their models again.

| Goal | Acceptance criteria |
| --- | --- |
| App icon | Use one recognizable design for Manager, Cleanup, shortcuts, the taskbar and Installed Apps. Check small and large sizes on light and dark backgrounds. |
| Model settings | Replace the JSON box with labeled fields generated from model metadata. Use lists for choices, switches for booleans and validated number fields with units and bounds where available. Start with Model defaults, offer supported presets and provide Reset. Changing models clears incompatible settings. |
| Downloads | Show Resume when the selected variant has a partial download. Reuse speech.cpp verification. Test cancellation, restart, resume and final integrity on a real model before release. Defer a separate download manager. |
| Elevation | Open and browse Manager without UAC. Request elevation only for protected file or machine registration changes through a narrowly scoped helper. Cancelling leaves the current selection and existing voices intact. |
| Upgrade | Test a 0.2.0 to 0.3.0 MSI upgrade on a clean VM. Preserve model files, voice IDs and settings. Verify speech from 32-bit and 64-bit clients after upgrade and check uninstall separately. |
| Check for updates | Provide a manual GitHub release check. Compare stable versions numerically, show installed and available versions and open the release page on request. Handle offline, private repository access and rate limits distinctly. Never embed credentials or install silently. |
| Windows settings | Open classic Text to Speech properties from Manager with **Windows Settings**. Provide directions if the settings link fails. Explain that classic SAPI5 applications can have their own voice lists. |
| Manager layout | Group model selection, voice creation and installed voices. Show download state beside the selected model, give each section a clear primary action and keep advanced fields collapsible. Check keyboard navigation, screen reader labels, high contrast and 100–200% scaling. |

Decide how private releases will be accessed before implementing update checks. A public release feed or authenticated access is needed for users who cannot query the private repository anonymously.

### Low-effort additions from speech.cpp 0.20.0

- Show the catalog's starting model for the chosen language and mark the default file variant. Keep explicit user choices. These labels do not imply hardware compatibility.
- Show speaker descriptions and language hints beside the selected voice. Keep the original speaker ID for synthesis.
- Show model license, source and sample rate when available after download. Distinguish support for external voice files from a requirement for them.
- Use option choices, defaults and inclusive or exclusive limits for validation. Omit unset values so the runtime applies its own defaults.
- Display saved and remaining download bytes and the transfer rate when available. Keep the existing integrity check.
- Offer an on-demand **PC Specs** summary with CPU, GPU and memory from "speech devices --json". Avoid promising that a model fits based on file size alone.

See [catalog and device commands](https://github.com/nyosegawa/speech.cpp/blob/v0.20.0/docs/cli.md) and [model metadata](https://github.com/nyosegawa/speech.cpp/blob/v0.20.0/docs/c-api.md#model-information-as-json). The upstream update command checks speech.cpp only. Keep the private runtime pinned and check SapiBridge releases separately.

## Delivery order

Current status: the private runtime, shared worker, idle shutdown and offline MSI have passed local integration tests. MSI installation, speech and removal were exercised on the development PC. SapiBridge Cleanup supports manual review of missing COM registrations. Version 0.2 adds a native Manager, model and variant selection, download, cancellation and Windows voice creation. The installer includes the runtime. Users select models after installation. Version 0.3 adds local preview, model-aware settings, on-demand elevation, hardware guidance and manual release checks. Clean-VM qualification, editing existing voices, automatic update installation and broader lifecycle controls remain open.

7. **Private runtime.** Pin the speech.cpp Windows build and model by SHA-256. Keep both SAPI architectures, one x64 host and a private runtime in the MSI. Offer preloaded model packs separately. Use worker protocol 4 over pipes. No managed TCP listener, port discovery or service.
8. **Process lifetime.** Load on first speech, share inference across applications, serialize work with cancellable waits, close the worker on idle or host exit. Test concurrency, crash recovery, offline use, cleanup and HTTP compatibility. Profile cold start and memory on CPU-only and GPU machines. Add memory-saving, balanced and preload profiles.
9. **Registration.** Move privileged registration into a narrow native helper. Keep stable IDs, undo owned changes, test both registry views and elevate only for machine changes. Separate protected install files from per-user settings.
10. **SapiBridge Manager.** Native accessible voice list, add/edit/duplicate, preview via SAPI, restore defaults and advanced controls generated from worker metadata or /v1/models. Support managed, external speech.cpp and generic HTTP profiles. Keep UI frameworks out of the adapter.
11. **Models.** Curated catalog with license, disk requirements, speaker/language discovery, progress, resume, import and checksum verification. Never silently fetch a model on a speech request.
12. **Installer.** Signed installer, repair, upgrade and removal with optional retention of models. Keep local speech independent of network access after model selection. Test on a clean Windows VM without developer tools. Review redistribution licenses before publishing.
13. **Updates.** Independently version the app, runtime and model packs. Validate signed manifests, stage upgrades, preserve IDs and allow rollback. No forced updates or telemetry.
14. **Efficiency.** Compare worker overhead with hosting the C API out of process. Keep a single model allocation and measure app impact before switching.
15. **Polish.** Presets, pronunciation dictionaries, sanitized diagnostics, optional tray controls and voice sharing without credentials.

## Constraints

Keep GPU libraries and model weights outside SAPI client processes. A synchronous Speak call still waits for synthesis. Avoid background work during enumeration and avoid an always-running manager. Existing HTTP users must retain explicit control over their endpoints. Keep managed assets relative to the installed binaries. Do not resolve executable paths from JSON, PATH or the calling application's directory.
