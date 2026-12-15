# Security Policy

## Supported versions

Only the latest release of each application (Macro, DirectStats, Unsearchable)
receives security fixes.

## Reporting a vulnerability

**Please do not report security vulnerabilities through public GitHub issues.**

Open a GitHub security advisory ("Report a vulnerability" under the repository's
Security tab) or contact the maintainers privately. Include:

- The affected application and version.
- Step-by-step instructions or a proof of concept.
- The potential impact.

We aim to acknowledge reports within 7 days and will keep you informed of
progress toward a fix and disclosure timeline.

## Design notes relevant to security

OpenWare applications deliberately avoid risky behaviour:

- **No network access.** The applications make no network connections; macro
  recordings never leave the machine and are stored only in a user-chosen file.
- **Macro input capture** uses the X11 RECORD extension and never attempts to
  bypass Wayland security. On Wayland, recording is unavailable and the
  application says so rather than working around the security model.
- **No automatic destructive actions.** DirectStats never deletes anything and
  Unsearchable never modifies indexed files. Any file-modifying feature would
  require explicit user confirmation.
- **No privileged components.** No setuid binaries, no daemons, no root.
- **Minimal attack surface:** Qt 6 (LGPL-3/MIT-class dual availability), libX11,
  libXtst, SQLite — all widely audited system libraries.

## Known limitations

- X11 input recording (Macro) can capture *all* input on the display while
  recording is active, including into other applications. The application only
  stores input while the user has explicitly started a recording, and stores it
  only in the local file the user saves. We do not obfuscate keystrokes; treat
  recordings as sensitive files.
