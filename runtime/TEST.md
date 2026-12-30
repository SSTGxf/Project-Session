# In-game diagnostics only

This is an experimental trace build for the v0.1.1 Windows x64 Skate 2 port with the d3d11-backend runtime. It does not enable online play or change session results.

1. Close the game. Make a separate copy of your working game folder in a writable location. Keep your original intact and back up any external save data.
2. In the copy only, replace BOTH rexruntime.dll and rexgpu-xenos.dll beside skate2.exe with the files from this same ZIP. Never mix builds. Keep the other files in place. Start the copy with its usual launcher.
3. Enter offline Free Skate, wait ten seconds, return and select EA Nation once. Record the displayed error and quit. No server is required for this trace.
4. Look for session-events.tsv in the process working directory. The columns are monotonic milliseconds, event and unsigned value. XGI message IDs are decimal. Compare offline activity with the menu attempt. No player names, addresses or credentials are logged by the added instrumentation.
5. Revert by using the untouched original. If the copy fails to start, stop testing the copy. Do not replace system DLLs.
