# Contributing to OpenWare

Thank you for considering contributing to OpenWare! Contributions of code,
documentation, packaging, translations and bug reports are all welcome.

## Getting started

1. Fork the repository and clone your fork.
2. Install build dependencies (see the main [README](README.md)).
3. Pick one application directory — each builds independently:
   ```bash
   cmake -S Macro -B Macro/build -DCMAKE_BUILD_TYPE=Debug
   cmake --build Macro/build -j"$(nproc)"
   ctest --test-dir Macro/build --output-on-failure
   ```

## Ground rules

- **C++20 + Qt 6 Widgets.** Keep dependencies minimal; ask before adding a new one.
- **No telemetry, ever.** No network calls, analytics or tracking. Network access
  must not be required for any feature.
- **Respect the platform.** Do not bypass Wayland or desktop security mechanisms;
  document limitations instead.
- **Keep the design language.** Minimalist, monochrome, consistent spacing —
  match the style of the existing applications.
- **Every user-visible change needs a build that compiles with no warnings** and,
  where applicable, a unit test under `tests/`.
- All new files carry the MIT licence header (see existing sources).

## Commit style

Use short imperative subjects, e.g. `Macro: fix pause during infinite playback`.
Reference issues in the body when relevant.

## Pull requests

- Keep PRs focused: one feature or fix per PR.
- Ensure `ctest` passes for the affected application.
- Describe what changed and why; include screenshots for UI changes.
- New packaging (AUR, Flathub, PPA) contributions are especially welcome —
  please test them on the target distribution first.

## Reporting bugs

Open an issue with: distribution + desktop environment (Wayland or X11), the
application and version, steps to reproduce, expected and actual behaviour, and
any console output.

## Licensing

By contributing you agree that your contributions are licensed under the MIT
License of this project.
