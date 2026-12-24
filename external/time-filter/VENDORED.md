# Vendored: Sendspin time filter

- Source: `github.com/Sendspin/time-filter`, commit `531e2707a6e82f30efe335b0f87eaa4b29390021`
  (2026-10-14).
- Licence: Apache-2.0, in `LICENSE` beside this file.
- Files: `cpp/sendspin_time_filter.h` and `cpp/sendspin_time_filter.cpp` as
  `sendspin_time_filter.h` and `sendspin_time_filter.cpp`, with `README.md`, `docs/theory.md`
  and `LICENSE`, all unmodified.

The Sendspin specification requires a player to use this filter to map server timestamps to its
own clock (`messaging.md`, Clock Synchronization). `libs/sendspin` builds it as its own target,
`iclforge_sendspin_time_filter`, outside the project's warning set, so the files stay as upstream
wrote them. Update by replacing the five files from a newer commit and changing the commit
above.
