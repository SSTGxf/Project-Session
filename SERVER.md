# SessionServer for Windows x64

Close any running copy of SessionServer. Extract the complete ZIP to a separate folder and double-click SelfTest.cmd. This starts the relay on 127.0.0.1 UDP 27020 and starts two synthetic clients on the same PC. It stops those processes after the test. Expect each probe to receive the other ID and a PASS line. No game files or firewall changes are needed.

Running SessionServer.exe alone waits on loopback with room 12345. Ctrl+C stops it. The relay currently understands Project Session test poses only. It cannot accept Skate 2 connections. Do not expose this unauthenticated prototype to the internet or forward its port.

The separate runtime diagnostic build collects actual game events. It does not exchange poses with this test server.
