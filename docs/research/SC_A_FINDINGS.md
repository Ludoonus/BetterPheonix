# SC-A findings: Windows transport probe (measured 2026-12-11)

Tooling: `native/probe/spotify_session_probe.cpp` (enumerate `GlobalSystemMediaTransportControlsSessionManager`
sessions, report source AUMID, playback status, advertised controls, timeline, media properties) and
`native/probe/gsm_tc_selftest.cpp` (in-process `MediaPlayer` session proving the enumeration code path and
cross-process visibility). Build: MSVC 14.44 + SDK 10.0.28000, `runtimeobject.lib windowsapp.lib`.

Results on this machine:

1. The enumeration path is correct: the self-test's playing `MediaPlayer` is seen cross-process by the probe
   with playback status, enabled controls and a 20 s timeline in 100 ns units.
2. Spotify desktop (7 processes, track loaded, confirmed rendering audio via the app UI) registers **no**
   GSMTC session at all — while playing, while foregrounded, after media-key and UI play. `GetSessions()`
   returns 0. This is a property of this Spotify client/OS pairing, not of the probe.
3. Consequence for the increments: SC-B's "selected local Spotify session" has no Spotify source here; the
   panel can only bind to sessions apps actually expose (browser media, MediaPlayer, …). Full Spotify
   playback state and commands upstream come from Discord's Spotify socket + the Web API, which is SC-D
   territory and needs a deliberate user authorization flow (playback writes additionally require Premium).

Per the increment table this is a research result only: no visible plugin, no claimed Spotify Connect parity.