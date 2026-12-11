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

## Re-measurement (2026-12-11, later session)

Spotify client is now version **1.3.1.234** (`%AppData%\Spotify\Spotify.exe`, 7 processes). Added
`native/probe/audio_session_probe.cpp` (Core Audio `IAudioSessionManager2` enumeration). Measured:

- Spotify's render session is present and **active** (state=1, display name "Spotify", pid 55508) while
  playing — the client really renders audio.
- GSMTC still returns **0 sessions**: MTA and STA apartments, foregrounded window, media-key toggles,
  and 16 s of polling after play all report zero.
- The user confirmed the Windows volume/media flyout shows **no** Spotify card while playing.

Conclusion stands for the new client: Spotify 1.3.1.x does not register a SystemMediaTransportControls
session on this PC, so SC-B cannot bind a Spotify session locally. Available local sources without SC-D
authorization: window-title metadata ("Artist - Track") and media-key transport (play/pause/next/prev
via `keybd_event`), which is what an SC-B increment can honestly ship as.
