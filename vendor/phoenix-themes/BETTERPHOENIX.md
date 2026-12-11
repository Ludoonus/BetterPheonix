# BetterPhoenix native theme backend

Vendored from sh-ayu/phoenix-themes at commit 19233b0dfca14658b2b4787169493660af5a655b. SOURCE.json records upstream and retained file hashes. MIT and bundled MinHook licences are retained.

Changes: the upstream installer/updater launcher is replaced by a console launcher accepting an explicit client executable and private theme data directory. There are no shortcut writes, appdata installs, download calls, Sunbird injection, or account-access patches in that launcher. Defaults disable optional Sunbird and font override behavior. DLL relaunch handling targets only its own selected executable and no longer injects Sunbird. Loading primary configuration no longer merges a default Sunbird adapter file. The upstream build entry forwards to scripts/build-native.ps1, whose output and temporary files remain under build/native.

Run build/native/dist/betterphoenix-native.exe --help for arguments. Initial Ember colors have been observed on the native Friends screen in Windows Phoenix build 2.0.101321; broad rendering compatibility remains unverified. A successful --dry-run validates file format and rejects obvious Electron installations; it does not establish Phoenix identity or rendering compatibility. The DLL uses D3D11 buffer transformations and geometry/color heuristics, not a DOM or general CSS engine.

All three upstream native test modes passed: cjk_fallback, all, custom_file. The launcher help, Electron-marker rejection and installation-bootstrap rejection checks passed. Those build checks did not launch Discord.

Follow-up validation: the launcher now refuses installer.db + Update.exe bootstrap directories. Rebuilt launcher rejects the installed root Discord updater. A newly downloaded stable Phoenix payload at phoenix-2.0.101321 is x64 and imports D3D11, DXGI, DirectWrite, DirectComposition, and D3DCompiler; no client process was executed during this static inspection.

Profile environment: the launcher never sets PHOENIX_HOME and passes no Discord profile flags. Unused Sunbird interop paths resolve directly below the private theme data directory. A file-only dry run against stable phoenix-2.0.101321/Discord.exe passed. The rebuilt backend again passed all three upstream native test modes. Raw check results are retained locally in build/native/verification.log.

Runtime follow-up: a separately launched native instance loaded the Ember CSS, installed the D3D11 hooks and displayed the normal signed-in Friends screen with the palette applied. Temporary PNG image loading and file reload were exercised, then the original theme was restored. Wallpaper visual quality, broader screens and media behavior remain pending. Personal window captures and runtime receipts stay under the ignored .local/ directory.
